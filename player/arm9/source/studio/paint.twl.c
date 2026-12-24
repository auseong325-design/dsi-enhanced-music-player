// The paint page: a sheet below, the whole picture above. Pens, fills,
// shapes, stamps and words on two layers; PNG files that open again as they
// were left. Diary pictures, covers and stamps are drawn here too.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <nds.h>
#include "shell.h"
#include "files.h"
#include "icons.h"
#include "stamp.h"
#include "paint.h"
#include "replay.h"
#include "snap.h"
#include "../../../studio.twl/trail.h"

enum { BAR = 164, SHOW_W = 176, SHOW_H = 132 };
enum { T_INK, T_ERASE, T_FILL, T_PICK, T_SELECT, T_TEXT, T_HAND, T_SHAPE, T_STAMP };
enum { F_NONE, F_THIN, F_THICK, F_ERASE, F_EXTRA, F_SHAPE, F_STAMP, F_COLOR };
enum { M_NONE, M_STROKE, M_PAN, M_MARQUEE, M_SHAPE, M_STAMP, M_PIECE, M_TEXT, M_SWALLOW, M_SIZE, M_FIELD };
enum { B_THIN = 1, B_THICK, B_ERASE, B_EXTRA, B_SHAPE, B_STAMP, B_TRAY = 10, B_UNDO = 20, B_ZOOM, B_MENU,
       B_INK = 30, B_CLEAR = 45, B_TOOL = 50, B_FORM = 60, B_PAGE_UP = 70, B_PAGE_DOWN, B_TIMES,
       B_P_SIZE = 80, B_P_FLIP, B_P_COPY, B_P_STAMP, B_P_DROP, B_P_PUT, B_CRAYON = 100, B_SHADE = 120, B_BOX = 200 };

paint_job_t paint_job;

static canvas_t *cv;
static void *room, *ring, *tracks;
static trail_t trail;               // how it is drawn, for the replay page
static bool looking;                // the sheet waits while that page is open
static int job;
static note_t note;
static char old_file[NOTE_PATH], stamp_file[128];
static bool dirty, visiting;       // visiting: the stamp box was opened from here
static uint32_t drafted, touched_at, saved_done;
static uint32_t strokes;
static uint16_t *trace;             // a photo under the sheet, to draw after; not part of the picture

static int tool, back_tool, thin, thick, extra, shape, tray, times, mode, flyout;
static bool hidden, mirror, all_view, all_show;
static int vx, vy, zoom;            // the upper left pixel of the view
static int hx, hy, hvx, hvy;        // where a drag began
static int mx0, my0, mx1, my1;      // the frame of a selection or a shape
static struct { uint16_t *px; int w, h, x, y, by, cx, cy; bool cut, on; } piece;
static struct { int x, y, w, h; } show;
static int wx0, wy0, wx1, wy1;      // of the upper picture, still to be drawn
static uint32_t key_at, said_size;
static bool key_used;
static stamp_box_t box = {.x = 4, .y = BAR - 66, .cols = 7, .rows = 2, .cell = 32};
static bool box_more;

static const uint8_t range[INK_COUNT][2] = {{1, 8}, {1, 16}, {3, 32}, {4, 32}, {6, 36}, {3, 28}, {3, 32}, {8, 48}, {1, 10}, {2, 28}, {2, 48}};
static const uint8_t thins[4] = {INK_PENCIL, INK_PEN, INK_GEL, INK_LIGHT},
                     thicks[6] = {INK_BRUSH, INK_MARKER, INK_CRAYON, INK_CHALK, INK_SPRAY, INK_RAINBOW};
static const uint8_t ink_icon[INK_COUNT] = {IC_T_PENCIL, IC_T_PEN, IC_T_BRUSH, IC_T_MARKER, IC_T_LIGHT, IC_T_CRAYON, IC_T_CHALK, IC_T_SPRAY,
                                            IC_T_GEL, IC_T_RAINBOW, IC_T_ERASER};
static const uint8_t extra_icon[] = {0, 0, IC_T_FILL, IC_T_PICK, IC_T_SELECT, IC_T_TEXT, IC_T_HAND};

static const char *ink_name(int ink)
{
    static const char *const ko[] = {"연필", "펜", "붓", "마커", "형광펜", "크레용", "분필", "뿌리개", "젤리펜", "무지개", "지우개"};
    static const char *const en[] = {"Pencil", "Pen", "Brush", "Marker", "Lighter", "Crayon", "Chalk", "Spray", "Gel", "Rainbow", "Eraser"};
    return language_en ? en[ink] : ko[ink];
}

int paint_ink_icon(int i) { return ink_icon[(unsigned)i < INK_COUNT ? i : INK_PEN]; }
static int ink(void) { return tool == T_ERASE ? INK_ERASER : sp.ink % INK_ERASER; }
static uint16_t color(void) { return sp.recent[tray] | 0x8000; }
static bool is_thin(int i) { return i == INK_PENCIL || i == INK_PEN || i == INK_GEL || i == INK_LIGHT; }

static int size_of(int i)
{
    int n = sp.size[i];
    return n < range[i][0] ? range[i][0] : n > range[i][1] ? range[i][1] : n;
}

static pen_t pen(void)
{
    const int i = ink();
    return (pen_t){.ink = i, .size = size_of(i), .mirror = mirror, .color = color(), .seed = ++strokes * 77};
}

// ---------------------------------------------------------------------------
// The view

static int fly_top(void)
{
    switch (flyout)
    {
    case F_THIN: case F_SHAPE: return BAR - 54;
    case F_THICK: return BAR - 64;
    case F_ERASE: return BAR - 26;
    case F_EXTRA: return BAR - 41;
    case F_STAMP: return BAR - 70;
    case F_COLOR: return BAR - 66;
    }
    return BAR;
}

// The size slider of the open drawer, or -1.
static int size_y(void)
{
    return flyout == F_THIN || flyout == F_THICK || flyout == F_SHAPE || flyout == F_ERASE ? BAR - 23 : -1;
}

static int view_h(void) { return hidden && !piece.on ? 192 : fly_top(); }
static int full_h(void) { return hidden && !piece.on ? 192 : BAR; }

static void hold_view(void)
{
    const int w = 256 / zoom, h = full_h() / zoom;
    if (cv->w <= w) vx = -(w - cv->w) / 2;
    else vx = vx < 0 ? 0 : vx > cv->w - w ? cv->w - w : vx;
    if (cv->h <= h) vy = -(h - cv->h) / 2;
    else vy = vy < 0 ? 0 : vy > cv->h - h ? cv->h - h : vy;
}

static void show_at(int x, int y)       // this pixel into the middle
{
    vx = x - 128 / zoom;
    vy = y - full_h() / 2 / zoom;
    hold_view();
    all_view = all_show = true;
}

static void set_zoom(int z)
{
    // Around the last stroke if it is in view, else around the middle.
    int x = vx + 128 / zoom, y = vy + full_h() / 2 / zoom;
    if (strokes && cv->px / 256 >= vx && cv->px / 256 < vx + 256 / zoom && cv->py / 256 >= vy && cv->py / 256 < vy + full_h() / zoom)
    { x = cv->px / 256; y = cv->py / 256; }
    zoom = z;
    show_at(x, y);
}

static void first_view(void)
{
    zoom = cv->w <= 32 && cv->h <= 32 ? 4 : cv->w <= 64 && cv->h <= 64 ? 2 : 1;
    if (cv->w * 8 <= 256 && cv->h * 8 <= BAR) zoom = 8;
    vx = vy = 0;
    hold_view();
    // The picture above, as large as it fits.
    int w = SHOW_W, h = cv->h * SHOW_W / cv->w;
    if (h > SHOW_H) { h = SHOW_H; w = cv->w * SHOW_H / cv->h; }
    for (int k = 8; k > 1; k--) if (cv->w * k <= SHOW_W && cv->h * k <= SHOW_H) { w = cv->w * k; h = cv->h * k; break; }
    show.w = w; show.h = h;
    show.x = 128 - w / 2; show.y = 90 - h / 2;
}

static void lay_flyout(int f)
{
    if (flyout == F_STAMP && f != F_STAMP && tool != T_STAMP) stamps_free();
    flyout = f;
    if (f == F_STAMP) stamps_open();
    redraw_all();
}

// ---------------------------------------------------------------------------
// The sheet

static void sheet_free(void)
{
    free(piece.px);
    memset(&piece, 0, sizeof(piece));
    free(cv); free(room); free(ring); free(tracks); free(trace);
    cv = NULL;
    room = ring = tracks = NULL;
    trace = NULL;
}

static void *trail_room;       // of the picture that is being opened

static bool sheet_new(int w, int h, int paper)
{
    sheet_free();
    cv = calloc(1, sizeof(*cv));
    room = big_alloc(canvas_bytes(w, h, 2));
    size_t undo = 1024 * 1024;
    while (!(ring = big_alloc(undo)) && undo > 128 * 1024) undo /= 2;
    if (!cv || !room || !ring || !canvas_init(cv, room, w, h, 2, ring, undo)) { sheet_free(); return false; }
    canvas_wipe(cv, paper);
    cv->active = 1;
    // Without room for it only the replay is missing.
    if (job == JOB_PICTURE || job == JOB_COVER) tracks = trail_room ? trail_room : big_alloc(TRAIL_ROOM);
    trail_start(&trail, cv, tracks, TRAIL_ROOM, 0);
    dirty = false;
    strokes = 0;
    mode = M_NONE;
    first_view();
    return true;
}

static bool layer_empty(int l)
{
    for (int i = 0; i < cv->w * cv->h; i++) if (cv->layer[l][i] & 0x8000) return false;
    return true;
}

static void piece_put(void)
{
    if (!piece.on) return;
    canvas_end(cv);
    free(piece.px);
    memset(&piece, 0, sizeof(piece));
    dirty = true;
    touched_at = ms();
    hold_view();
    redraw_all();
}

static void piece_lay(void)
{
    canvas_revert(cv);
    if (piece.cut) canvas_cut(cv, NULL, piece.cx, piece.cy, piece.w, piece.h, true);
    canvas_paste(cv, piece.px, piece.w, piece.h, piece.x, piece.y, piece.by);
    all_view = true;
}

static void piece_take(uint16_t *px, int w, int h, int x, int y, bool cut)
{
    piece.px = px;
    piece.w = w; piece.h = h;
    piece.x = piece.cx = x; piece.y = piece.cy = y;
    piece.by = 1;
    piece.cut = cut;
    piece.on = true;
    canvas_begin(cv);
    piece_lay();
    redraw_all();
}

static void piece_drop(bool erase)
{
    canvas_revert(cv);
    if (erase && piece.cut) canvas_cut(cv, NULL, piece.cx, piece.cy, piece.w, piece.h, true);
    piece_put();
}

static void change_size(int step)
{
    const int i = ink();
    int n = size_of(i);
    n += step * (n >= 24 ? 4 : n >= 10 ? 2 : 1);
    sp.size[i] = n < 1 ? 1 : n;
    sp.size[i] = size_of(i);
    said_size = ms() + 1200;
    prefs_changed();
}

static void take_color(uint16_t c)
{
    sp.recent[tray] = c | 0x8000;
    sp.color = c | 0x8000;
    prefs_changed();
}

static void pick_tool(int t)
{
    if (t != T_PICK && t != T_ERASE) back_tool = t;
    tool = t;
    piece_put();
}

static void pick_ink(int i)
{
    sp.ink = i;
    if (is_thin(i)) thin = i; else thick = i;
    pick_tool(T_INK);
    prefs_changed();
}

// A dark sheet asks for a light pen, and the other way round.
static void suit_paper(int paper)
{
    const uint16_t c = color(), white = palette16[3], black = palette16[0];
    const bool dark = paper == PAPER_BLACK || paper == PAPER_BOARD;
    if (dark && c == black)
        for (int i = 0; i < 8; i++) if (sp.recent[i] == white) { tray = i; break; }
    if (!dark && c == white)
        for (int i = 0; i < 8; i++) if (sp.recent[i] == black) { tray = i; break; }
    if (paper == PAPER_BLACK) pick_ink(INK_GEL);
    if (paper == PAPER_BOARD) pick_ink(INK_CHALK);
    if (!dark && (sp.ink == INK_GEL || sp.ink == INK_CHALK)) pick_ink(INK_PEN);
}

// ---------------------------------------------------------------------------
// Files

void paint_job_free(void)
{
    free(paint_job.layer[0]);
    free(paint_job.layer[1]);
    memset(&paint_job, 0, sizeof(paint_job));
}

static void page_close(void)
{
    pen_stop();
    if (!looking) sheet_free();
    stamps_free();
    flyout = F_NONE;
}

static void no_visit(void) { visiting = false; }

static bool cover_begin(bool folder)
{
    note_begin(&note, NOTE_PAINT);
    if (!*note.song) return false;
    note.pin = PIN_COVER;
    char *end = strrchr(note.song, '/');
    if (folder && end)
    {
        end[1] = 0;
        note.at = 0;            // the folder, not one song
        clip_text(note.title, sizeof(note.title), now()->np.info.tags.album[0] ? now()->np.info.tags.album : note.title);
        note.len = 0;
    }
    return true;
}

typedef struct { uint32_t job; note_t note; char stamp[128]; } draft_head_t;

static bool take_picture(drawing_t *p)
{
    const bool layers = p->layers == 2;
    trail_room = p->trail;
    const bool made = sheet_new(p->w, p->h, layers ? p->paper % PAPER_COUNT : PAPER_WHITE);
    trail_room = NULL;
    if (!made) return false;
    const size_t n = (size_t)p->w * p->h;
    memcpy(cv->layer[0], p->px, n * 2);
    if (layers) memcpy(cv->layer[1], p->px + n, n * 2);
    if (layers) cv->active = p->active & 1;
    // A picture that began somewhere else has no beginning to show.
    if (tracks && p->trail)
    {
        if (tracks != p->trail) free(tracks);
        tracks = p->trail;
        p->trail = NULL;
        trail_start(&trail, cv, tracks, TRAIL_ROOM, p->trail_bytes);
    }
    else if (!layer_empty(0) || !layer_empty(1)) trail_start(&trail, cv, NULL, 0, 0);
    canvas_flatten(cv, 0, 0, p->w, p->h);
    return true;
}

static bool save(void);
static void draft(void);

// The drawer closes while the replay page is open.
static void not_back(void)
{
    looking = false;
    if (!save()) draft();
    page_close();
}

static bool page_open(const char *arg)
{
    const bool back_again = looking;
    looking = false;
    if (back_again) on_leaving(NULL);
    if (back_again && !arg && cv)
    {
        title("");
        action("");
        touched_at = ms();
        pen_start();
        return true;
    }
    static char again[NOTE_PATH + 16];
    if (!arg && visiting && *old_file) { full_path(old_file, again, sizeof(again)); arg = again; }
    const bool stamping = visiting;
    visiting = false;
    if (paint_job.kind != JOB_PAGE) on_leaving(NULL);       // that page still waits
    page_close();
    job = JOB_PICTURE;
    old_file[0] = stamp_file[0] = 0;
    tool = back_tool = T_INK;
    if (sp.ink >= INK_ERASER) sp.ink = INK_PEN;
    thin = is_thin(sp.ink) ? sp.ink : INK_PEN;
    thick = is_thin(sp.ink) ? INK_BRUSH : sp.ink;
    extra = T_FILL;
    if (times < 1) times = 1;
    tray = 0;
    for (int i = 0; i < 8; i++) if (sp.recent[i] == sp.color) { tray = i; break; }
    hidden = mirror = false;
    drafted = touched_at = ms();
    title("");
    action("");
    note_begin(&note, NOTE_PAINT);
    bool ok = false;
    if (arg && !strcmp(arg, "@draft"))
    {
        char name[NOTE_PATH];
        size_t n;
        uint8_t *d = draft_get(name, &n);
        drawing_t p;
        if (!d || n <= sizeof(draft_head_t)) return false;
        const draft_head_t *head = (const draft_head_t *)d;
        note = head->note;
        note.title[sizeof(note.title) - 1] = note.artist[sizeof(note.artist) - 1] = note.song[sizeof(note.song) - 1] = 0;
        job = head->job == JOB_STAMP ? JOB_STAMP : JOB_PICTURE;
        clip_text(stamp_file, sizeof(stamp_file), head->stamp);
        clip_text(old_file, sizeof(old_file), name);
        if (!drawing_unpack(d + sizeof(draft_head_t), n - sizeof(draft_head_t), &p, true)) return false;
        ok = take_picture(&p);
        drawing_free(&p);
        dirty = ok;
    }
    else if (paint_job.kind && (!arg || !strcmp(arg, "@job")))
    {
        job = paint_job.kind;
        snprintf(stamp_file, sizeof(stamp_file), "%s", paint_job.path);
        ok = sheet_new(paint_job.w, paint_job.h, paint_job.paper);
        for (int l = 0; ok && l < 2; l++)
            if (paint_job.layer[l]) memcpy(cv->layer[l], paint_job.layer[l], paint_job.w * paint_job.h * 2);
        if (ok) canvas_flatten(cv, 0, 0, cv->w, cv->h);
        if (ok && job == JOB_STAMP) cv->active = 0;
        paint_job.changed = false;
    }
    else if (arg && (!strcmp(arg, "@cover") || !strcmp(arg, "@folder")))
    {
        if (!cover_begin(arg[1] == 'f')) { toast(TX("노래를 틀고 그려 주세요", "Play a song first")); return false; }
        job = JOB_COVER;
        ok = sheet_new(192, 192, PAPER_WHITE);
    }
    else if (arg)
    {
        drawing_t p;
        errno = 0;
        bool there = drawing_read(arg, &p, true) || (errno != ENOMEM && drawing_read(arg, &p, false));
        if (!there || p.w > CV_MAX_W || p.h > CV_MAX_H || p.w < 8 || p.h < 8)
        {
            toast(!there && errno == ENOMEM ? TX("메모리가 모자라요", "Not enough memory") : !there ? TX("그림을 열 수 없어요", "Cannot open the picture") : TX("너무 큰 그림이에요", "The picture is too large"));
            drawing_free(&p);
            return false;
        }
        ok = take_picture(&p);
        drawing_free(&p);
        const char *below = drawer_file(arg);
        if (below && notes_info(below, &note))
        {
            clip_text(old_file, sizeof(old_file), below);
            if (note.pin == PIN_COVER) job = JOB_COVER;
        }
    }
    else
    {
        ok = sheet_new(256, 192, sp.paper % PAPER_CLEAR);
        if (ok) suit_paper(cv->paper);
    }
    if (!ok) return false;
    if (stamping) { tool = T_STAMP; if (stamps_open()) box.chosen = stamps_at(0); }
    pen_start();
    return true;
}

bool paint_cover(bool folder) { return go(STUDIO_PAINT, folder ? "@folder" : "@cover"); }

static png_page_t as_page(void)
{
    return (png_page_t){.w = cv->w, .h = cv->h, .px = cv->flat, .layer = {cv->layer[0], cv->layer[1]}, .count = 2,
                        .active = cv->active, .paper = cv->paper, .trail = cv->log ? tracks : NULL,
                        .trail_bytes = trail.at};
}

// The picture for the page that waits for it.
static bool hand_over(void)
{
    const size_t n = (size_t)cv->w * cv->h * 2;
    for (int l = 0; l < 2; l++)
    {
        if (!paint_job.layer[l]) paint_job.layer[l] = malloc(n);
        if (!paint_job.layer[l]) return false;
        memcpy(paint_job.layer[l], cv->layer[l], n);
    }
    paint_job.paper = cv->paper;
    return true;
}

static bool save(void)
{
    piece_put();
    if (job == JOB_PAGE)
    {
        paint_job.changed = dirty;
        if (dirty && !hand_over()) return save_failed_notice();
        paint_job.paper = cv->paper;
        if (dirty && paint_job.done && !paint_job.done()) return false;
        dirty = false;
        return true;
    }
    if (!dirty) return true;
    if (layer_empty(0) && layer_empty(1) && !*old_file && !*stamp_file) { dirty = false; draft_clear(); return true; }
    canvas_show(cv, 3);
    if (job == JOB_STAMP)
    {
        if (!stamps_save(cv->flat, cv->w, cv->h, *stamp_file ? stamp_file : NULL)) return save_failed_notice();
        paint_job.changed = true;
    }
    else
    {
        static note_t n;
        n = note;
        static char path[NOTE_PATH + 16];
        if (*old_file) strcpy(n.file, old_file);
        else if (!notes_name_new(n.date, "png", n.file)) return save_failed_notice();
        full_path(n.file, path, sizeof(path));
        png_page_t p = as_page();
        if (!drawing_write(path, &p) || !notes_put(&n)) return save_failed_notice();
        strcpy(old_file, n.file);
        note = n;
        if (n.pin == PIN_COVER) cover_edited();
    }
    dirty = false;
    draft_clear();
    return true;
}

static void draft(void)
{
    if (job == JOB_PAGE && paint_job.draft) { if (hand_over()) paint_job.draft(); return; }
    png_page_t p = as_page();
    size_t n;
    uint8_t *d = drawing_pack(&p, sizeof(draft_head_t), &n);
    if (!d) return;
    draft_head_t *head = (draft_head_t *)d;
    head->job = job;
    head->note = note;
    strcpy(head->stamp, stamp_file);
    draft_put(STUDIO_PAINT, old_file, d, n);
    free(d);
}

// ---------------------------------------------------------------------------
// Drawing: the sheet below

static void dashes(int x, int y, int w, int h)
{
    const gfx_clip_t *c = &gfx_clip_rect;
    uint16_t *fb = utext_fb(BOT);
    for (int i = 0; i < 2 * (w + h); i++)
    {
        int px, py;
        if (i < w) { px = x + i; py = y; }
        else if (i < w + h) { px = x + w - 1; py = y + i - w; }
        else if (i < 2 * w + h) { px = x + 2 * w + h - 1 - i; py = y + h - 1; }
        else { px = x; py = y + 2 * (w + h) - 1 - i; }
        if (px < c->x0 || px >= c->x1 || py < c->y0 || py >= c->y1) continue;
        fb[py * 256 + px] = i & 4 ? RGB(255, 255, 255) : RGB(24, 24, 32);
    }
}

static void tint(int x, int y, int w, int h)     // a thin line of the grid
{
    const gfx_clip_t *c = &gfx_clip_rect;
    uint16_t *fb = utext_fb(BOT);
    for (int j = y < c->y0 ? c->y0 : y; j < y + h && j < c->y1; j++)
        for (int i = x < c->x0 ? c->x0 : x; i < x + w && i < c->x1; i++)
            fb[j * 256 + i] = blend(fb[j * 256 + i], RGB(96, 120, 160), 70);
}

// The photo to draw after, wherever nothing is painted: three eighths of it.
static void trace_draw(int x0, int y0, int x1, int y1)
{
    const int left = -vx * zoom, top = -vy * zoom;
    const uint16_t *a = cv->visible & 1 ? cv->layer[0] : NULL, *b = cv->visible & 2 ? cv->layer[1] : NULL;
    if (x0 < left) x0 = left;
    if (y0 < top) y0 = top;
    if (x1 > left + cv->w * zoom) x1 = left + cv->w * zoom;
    if (y1 > top + cv->h * zoom) y1 = top + cv->h * zoom;
    for (int y = y0; y < y1; y++)
    {
        const int row = (y - top) / zoom * cv->w;
        uint16_t *o = utext_fb(BOT) + y * 256;
        for (int x = x0, i = row + (x0 - left) / zoom, k = (x0 - left) % zoom; x < x1; x++)
        {
            if (!((a ? a[i] : 0) & 0x8000) && !((b ? b[i] : 0) & 0x8000))
            {
                const uint32_t p = o[x], half = ((p ^ trace[i]) >> 1 & 0x3def) + (p & trace[i]), low = ((p ^ half) >> 1 & 0x3def) + (p & half);
                o[x] = (((half ^ low) >> 1 & 0x3def) + (half & low)) | 0x8000;
            }
            if (++k == zoom) { k = 0; i++; }
        }
    }
}

static void sheet(int x0, int y0, int x1, int y1)
{
    const int h = view_h();
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > 256) x1 = 256;
    if (y1 > h) y1 = h;
    if (x1 <= x0 || y1 <= y0) return;
    gfx_clip(x0, y0, x1 - x0, y1 - y0);
    const uint16_t desk = blend(T->bg, T->text, 44);
    canvas_view(BOT, cv, vx, vy, zoom, 0, 0, 256, h, desk);
    if (trace) trace_draw(x0, y0, x1, y1);
    const int left = -vx * zoom, top = -vy * zoom, w = cv->w * zoom, tall = cv->h * zoom;
    if (sp.grid)
    {
        const int step = zoom == 8 ? 1 : zoom == 4 ? 4 : cv->w <= 64 ? 8 : 16;
        for (int x = step; x < cv->w; x += step) tint(left + x * zoom, top, 1, tall);
        for (int y = step; y < cv->h; y += step) tint(left, top + y * zoom, w, 1);
    }
    if (mirror)
        for (int y = top; y < top + tall; y += 8) rect(BOT, left + w / 2, y, 1, 4, T->accent);
    if (mode == M_MARQUEE)
        dashes(left + mx0 * zoom, top + my0 * zoom, (mx1 - mx0) * zoom, (my1 - my0) * zoom);
    if (piece.on)
        dashes(left + piece.x * zoom - 1, top + piece.y * zoom - 1, piece.w * piece.by * zoom + 2, piece.h * piece.by * zoom + 2);
    gfx_noclip();
}

// The whole picture above; coordinates of the canvas.
static void picture(int x0, int y0, int x1, int y1)
{
    canvas_small(TOP, cv, show.x, show.y, show.w, show.h, x0, y0, x1, y1);
    // The part that is below, unless that is all of it.
    const int vw = 256 / zoom, vh = full_h() / zoom;
    if (vw >= cv->w && vh >= cv->h) return;
    int fx0 = vx < 0 ? 0 : vx, fy0 = vy < 0 ? 0 : vy, fx1 = vx + vw > cv->w ? cv->w : vx + vw, fy1 = vy + vh > cv->h ? cv->h : vy + vh;
    fx0 = show.x + fx0 * show.w / cv->w; fx1 = show.x + fx1 * show.w / cv->w;
    fy0 = show.y + fy0 * show.h / cv->h; fy1 = show.y + fy1 * show.h / cv->h;
    const uint16_t red = RGB(226, 44, 56);
    rect(TOP, fx0, fy0, fx1 - fx0, 1, red); rect(TOP, fx0, fy1 - 1, fx1 - fx0, 1, red);
    rect(TOP, fx0, fy0, 1, fy1 - fy0, red); rect(TOP, fx1 - 1, fy0, 1, fy1 - fy0, red);
}

static void song_line(void)
{
    const now_playing_t *np = &now()->np;
    char left[128], time[40], right[32];
    const char *words = saying();
    left[0] = time[0] = 0;
    if (words) clip_text(left, sizeof(left), words);
    else if (ms() < said_size) snprintf(left, sizeof(left), "%s %d", ink_name(ink()), size_of(ink()));
    else if (job == JOB_COVER) snprintf(left, sizeof(left), TX("%s 표지", "Cover: %s"), note.title);
    else if (np->valid)
    {
        char a[16], b[16];
        const char *name = strrchr(np->path, '/');
        clip_text(left, sizeof(left), np->info.tags.title[0] ? np->info.tags.title : name ? name + 1 : np->path);
        fmt_time(a, sizeof(a), np->pos_ms);
        fmt_time(b, sizeof(b), np->len_ms);
        snprintf(time, sizeof(time), "%s / %s", a, b);
    }
    snprintf(right, sizeof(right), TX("레이어 %d/2", "Layer %d/2"), cv->active + 1);
    if (!part(1, hs(hs(hs(hi(9, words != NULL), left), time), right))) return;
    panel(TOP, 8, 164, 240, 22);
    const int rw = utext_width(right), tw = *time ? utext_width(time) + 8 : 0;
    int x = 15;
    if (*time) { sprite_draw(TOP, &icons[IC_NOTE], 15, 169, T->accent); x = 28; }
    int w = 241 - rw - 8 - x - tw;
    if (utext_width(left) < w) w = utext_width(left);
    label(TOP, x, 169, w, left, T->text, LEFT);
    if (*time) label(TOP, x + w + 8, 169, tw - 8, time, T->sub, LEFT);
    label(TOP, 241 - rw, 169, rw, right, T->accent_dark, LEFT);
}

// ---------------------------------------------------------------------------
// Drawing: tools

static int at_x(int x, int w) { return sp.left ? 256 - x - w : x; }

static void slider(int y)
{
    const int i = ink(), lo = range[i][0], hi_ = range[i][1], n = size_of(i);
    if (!part(2, hi(hi(hi(y, i), n), color()))) return;
    fill(BOT, 4, y, 248, 20, T->bg);
    // A wedge from the finest line to the thickest.
    const uint16_t body = blend(T->bg, T->text, 90);
    for (int x = 0; x < 180; x++) { int h = 1 + x * 14 / 180; rect(BOT, 10 + x, y + 10 - h / 2, 1, h, body); }
    const int at = 10 + (n - lo) * 172 / (hi_ - lo);
    kit_button(BOT, at - 4, y + 1, 9, 18, true, NULL);
    char t[8];
    snprintf(t, sizeof(t), "%d", n);
    label(BOT, 196, y + 4, 20, t, T->text, RIGHT);
    int d = n > 18 ? 18 : n;
    const int cx = 236, cy = y + 10;
    for (int yy = -9; yy <= 9; yy++)
        for (int xx = -9; xx <= 9; xx++)
            if (4 * (xx * xx + yy * yy) <= d * d) rect(BOT, cx + xx, cy + yy, 1, 1, i == INK_ERASER ? body : i == INK_RAINBOW ? canvas_hue((xx + 9) * 10) : color());
}

static bool slide(const pad_t *p)
{
    const int i = ink();
    int n = range[i][0] + ((p->x - 10) * (range[i][1] - range[i][0]) + 86) / 172;
    sp.size[i] = n < range[i][0] ? range[i][0] : n > range[i][1] ? range[i][1] : n;
    prefs_changed();
    return true;
}

enum { FIELD_X = 160, FIELD_W = 80, FIELD_H = 56 };
static uint16_t field_at(int x, int y)
{
    if (x >= FIELD_W) return blend(RGB(255, 255, 255), RGB(0, 0, 0), y * 255 / (FIELD_H - 1));
    const uint16_t c = canvas_hue(x * 192 / FIELD_W);
    return y < FIELD_H / 2 ? blend(RGB(255, 255, 255), c, 40 + y * 215 / (FIELD_H / 2)) :
                             blend(c, RGB(0, 0, 0), (y - FIELD_H / 2) * 215 / (FIELD_H / 2));
}

static void flyout_draw(bool all)
{
    const int y = fly_top();
    if (all)
    {
        fill(BOT, 0, y, 256, BAR - y, T->bg);
        rect(BOT, 0, y, 256, 1, blend(T->line, T->text, 90));
    }
    switch (flyout)
    {
    case F_THIN:
        for (int i = 0; i < 4; i++)
            btn_icon(B_INK + thins[i], 4 + i * 62, y + 4, 61, 24, sp.ink == thins[i], ink_name(thins[i]), ink_icon[thins[i]]);
        slider(size_y());
        break;
    case F_THICK:
        for (int i = 0; i < 6; i++)
            btn_icon(B_INK + thicks[i], 3 + i * 42, y + 3, 41, 35, sp.ink == thicks[i], ink_name(thicks[i]), ink_icon[thicks[i]]);
        slider(size_y());
        break;
    case F_ERASE: slider(size_y()); break;
    case F_EXTRA:
    {
        static const char *const ko[] = {"채우기", "색 뽑기", "오리기", "글자", "손"};
        static const char *const en[] = {"Fill", "Pick", "Cut", "Text", "Hand"};
        for (int i = 0; i < 5; i++)
            btn_icon(B_TOOL + i, 3 + i * 50, y + 3, 49, 35, tool == T_FILL + i, language_en ? en[i] : ko[i], extra_icon[T_FILL + i]);
        break;
    }
    case F_SHAPE:
        for (int i = 0; i < SHAPE_COUNT; i++) btn_icon(B_FORM + i, 4 + i * 50, y + 4, 48, 24, shape == i, NULL, IC_S_LINE + i);
        slider(size_y());
        break;
    case F_STAMP:
    {
        box_more = stamp_box_draw(&box, B_BOX);
        char t[12];
        snprintf(t, sizeof(t), "%d/%d", box.page + 1, stamp_box_pages(&box));
        btn(B_PAGE_UP, 231, y + 4, 21, 20, false, t);
        snprintf(t, sizeof(t), "×%d", times);
        btn(B_TIMES, 231, y + 46, 21, 20, times > 1, t);
        btn(B_PAGE_DOWN, 231, y + 25, 21, 20, false, "+");
        break;
    }
    case F_COLOR:
        for (int i = 0; i < 16; i++)
        {
            const int x = 5 + i % 8 * 19, yy = y + 5 + i / 8 * 19;
            const bool on = color() == palette16[i] || focus() == B_CRAYON + i;
            zone(B_CRAYON + i, x, yy, 18, 18);
            if (!part(18 + i, on)) continue;
            rect(BOT, x, yy, 18, 18, on ? T->accent : blend(T->line, T->text, 90));
            rect(BOT, x + (on ? 2 : 1), yy + (on ? 2 : 1), on ? 14 : 16, on ? 14 : 16, palette16[i]);
        }
        // The colour in hand, darker and lighter.
        for (int i = 0; i < 8; i++)
        {
            const int x = 5 + i * 19;
            const uint16_t c = i < 4 ? shade(color(), i * 6 - 24) : shade(color(), i * 6 - 18);
            zone(B_SHADE + i, x, y + 45, 18, 16);
            if (!part(34 + i, hi(c, focus() == B_SHADE + i))) continue;
            rect(BOT, x, y + 45, 18, 16, focus() == B_SHADE + i ? T->accent : blend(T->line, T->text, 90));
            rect(BOT, x + 1, y + 46, 16, 14, c);
        }
        if (all)
        {
            rect(BOT, FIELD_X, y + 4, FIELD_W + 14, FIELD_H + 2, blend(T->line, T->text, 90));
            uint16_t *fb = utext_fb(BOT);
            for (int j = 0; j < FIELD_H; j++)
                for (int i = 0; i < FIELD_W + 12; i++) fb[(y + 5 + j) * 256 + FIELD_X + 1 + i] = field_at(i, j);
        }
        break;
    }
}

static void bar(bool all)
{
    if (all) { fill(BOT, 0, BAR, 256, 192 - BAR, T->bg); rect(BOT, 0, BAR, 256, 1, blend(T->line, T->text, 90)); }
    char t[12];
    if (piece.on)
    {
        snprintf(t, sizeof(t), TX("크기 ×%d", "Size ×%d"), piece.by);
        btn(B_P_SIZE, 3, 168, 50, 21, piece.by > 1, t);
        btn(B_P_FLIP, 55, 168, 44, 21, false, TX("뒤집기", "Flip"));
        btn(B_P_COPY, 101, 168, 34, 21, false, TX("복사", "Copy"));
        btn(B_P_STAMP, 137, 168, 34, 21, false, TX("도장", "Stamp"));
        btn(B_P_DROP, 173, 168, 34, 21, false, TX("빼기", "Drop"));
        btn(B_P_PUT, 209, 168, 44, 21, true, TX("놓기", "Place"));
        return;
    }
    const int b = 21;
    btn_icon(B_THIN, at_x(2, b), 167, b, 23, tool == T_INK && is_thin(sp.ink), NULL, ink_icon[thin]);
    btn_icon(B_THICK, at_x(23, b), 167, b, 23, tool == T_INK && !is_thin(sp.ink), NULL, ink_icon[thick]);
    btn_icon(B_ERASE, at_x(44, b), 167, b, 23, tool == T_ERASE, NULL, IC_T_ERASER);
    btn_icon(B_EXTRA, at_x(65, b), 167, b, 23, tool >= T_FILL && tool <= T_HAND, NULL, extra_icon[extra]);
    btn_icon(B_SHAPE, at_x(86, b), 167, b, 23, tool == T_SHAPE, NULL, tool == T_SHAPE ? IC_S_LINE + shape : IC_T_SHAPE);
    btn_icon(B_STAMP, at_x(107, b), 167, b, 23, tool == T_STAMP, NULL, IC_T_STAMP);
    for (int i = 0; i < 8; i++)
    {
        const int x = at_x(131 + i % 4 * 13, 12), y = 166 + i / 4 * 13;
        const bool on = tray == i, at = focus() == B_TRAY + i;
        zone(B_TRAY + i, x, y, 13, 13);
        if (!part(4 + i, hi(hi(sp.recent[i], on), at))) continue;
        rect(BOT, x, y, 12, 12, on || at ? T->text : blend(T->line, T->text, 90));
        if (on) rect(BOT, x + 1, y + 1, 10, 10, T->panel);
        rect(BOT, x + (on ? 2 : 1), y + (on ? 2 : 1), on ? 8 : 10, on ? 8 : 10, sp.recent[i]);
    }
    btn_icon(B_UNDO, at_x(186, b), 167, b, 23, false, NULL, IC_T_UNDO);
    snprintf(t, sizeof(t), TX("%d배", "%dx"), zoom);
    btn(B_ZOOM, at_x(208, 25), 167, 25, 23, zoom > 1, t);
    btn_icon(B_MENU, at_x(234, 20), 167, 20, 23, false, NULL, IC_MENU);
}

static void widen(int x, int y, int w, int h)
{
    if (wx1 <= wx0) { wx0 = x; wy0 = y; wx1 = x + w; wy1 = y + h; return; }
    if (x < wx0) wx0 = x;
    if (y < wy0) wy0 = y;
    if (x + w > wx1) wx1 = x + w;
    if (y + h > wy1) wy1 = y + h;
}

static void draw(bool all)
{
    int x, y, w, h;
    static unsigned turn;
    turn++;
    if (all)
    {
        const uint16_t edge = blend(T->line, T->text, 90);
        rect(TOP, show.x - 5, show.y - 5, show.w + 10, show.h + 10, edge);
        rect(TOP, show.x - 4, show.y - 4, show.w + 8, show.h + 8, RGB(255, 255, 255));
        all_view = all_show = true;
    }
    const bool some = canvas_take_dirty(cv, &x, &y, &w, &h);
    if (some) widen(x, y, w, h);
    if (all_view) sheet(0, 0, 256, 192);
    else if (some) sheet((x - vx) * zoom - 1, (y - vy) * zoom - 1, (x + w - vx) * zoom + 1, (y + h - vy) * zoom + 1);
    // Above, a stroke in progress follows a little later.
    if (all_show && (mode != M_PAN || !(turn & 1))) { widen(0, 0, cv->w, cv->h); all_show = false; }
    if (wx1 > wx0 && (!cv->drawing || !(turn & 3))) { picture(wx0, wy0, wx1, wy1); wx1 = wx0 = 0; }
    all_view = false;
    song_line();
    if (hidden && !piece.on) return;
    bar(all);
    if (flyout) flyout_draw(all);
}

// ---------------------------------------------------------------------------
// What the buttons do

static void menu(void);

static void papers(int i)
{
    if (i < 0) return;
    canvas_paper(cv, i);
    if (job == JOB_PICTURE) { sp.paper = i; prefs_changed(); }
    suit_paper(i);
    dirty = dirty || !layer_empty(0) || !layer_empty(1);
    redraw_all();
}

static void aids(int i)
{
    if (i == 0) mirror = !mirror;
    if (i == 1) { sp.grid = !sp.grid; prefs_changed(); }
}

static void replay(void)
{
    if (!cv->log || !trail.at) { toast(TX("그린 과정이 남아 있지 않아요", "The making was not kept")); return; }
    replay_from = (replay_from_t){cv, tracks, trail.at, &note};
    looking = true;
    on_leaving(not_back);
    if (!go(STUDIO_REPLAY, NULL)) looking = false;
}

// ---------------------------------------------------------------------------
// Photos

static void back_from_photo(void)
{
    title("");
    action("");
    touched_at = ms();
    all_view = all_show = true;
}

static void lay_photo(const uint16_t *px)
{
    if (!(cv->visible & 1)) canvas_show(cv, cv->visible | 1);
    canvas_begin(cv);
    cv->active = 0;
    canvas_paste(cv, px, cv->w, cv->h, 0, 0, 1);
    cv->active = 1;
    canvas_end(cv);
    dirty = true;
}

static void photo_sheet(uint16_t *px)       // the photo is the picture: on the lower layer
{
    back_from_photo();
    if (px) lay_photo(px);
    free(px);
}

static void photo_under(uint16_t *px)       // the photo is only there to draw after
{
    back_from_photo();
    if (!px) return;
    free(trace);
    trace = px;
}

static void take_photo(bool under)
{
    const snap_want_t want = {under ? TX("대고 그릴 사진", "A photo to trace") : job == JOB_COVER ? TX("표지로 쓸 사진", "A photo for the cover") :
                              TX("그림이 될 사진", "A photo as the picture"), cv->w, cv->h, true};
    if (ON_DSI) ask_photo(&want, under ? photo_under : photo_sheet);
}

static void layers(int i)
{
    if (i == 4 && !trace) { take_photo(true); return; }
    if (i == 5 && !trace) { take_photo(false); return; }
    if (i == 5)
    {
        // Below what the lower layer has.
        for (int k = 0; k < cv->w * cv->h; k++) if (cv->layer[0][k] & 0x8000) trace[k] = 0;
        lay_photo(trace);
    }
    if (i >= 4) { free(trace); trace = NULL; all_view = true; }
    if (i == 0) cv->active = !cv->active;
    else if (i == 1 || i == 2) canvas_show(cv, cv->visible ^ (i == 1 ? 2 : 1));
    else if (i == 3) { canvas_begin(cv); canvas_merge(cv); canvas_end(cv); cv->active = 0; dirty = true; }
    if (i == 0) toast(cv->active ? TX("위층에 그려요", "Drawing on the upper layer") : TX("아래층에 그려요", "Drawing on the lower layer"));
}

static void turns(int i)
{
    if (i < 0) return;
    canvas_begin(cv);
    if (i < 2) canvas_flip(cv, i == 1);
    else
    {
        if (i == 3) { cv->active ^= 1; canvas_erase(cv); cv->active ^= 1; }
        canvas_erase(cv);
    }
    canvas_end(cv);
    dirty = true;
    touched_at = ms();
}

static void new_one(int i)
{
    static const struct { short w, h; } size[] = {{256, 192}, {256, 384}, {192, 192}, {192, 192}, {64, 64}, {32, 32}};
    if (i < 0 || !save()) return;
    if (i == 2 || i == 3 || i >= 6)
    {
        if (!now()->np.valid) { toast(TX("노래를 틀고 그려 주세요", "Play a song first")); return; }
        page_close();
        if (!page_open(i == 2 || i == 6 ? "@cover" : "@folder")) back();
        else if (i >= 6) take_photo(false);
        redraw_all();
        return;
    }
    page_close();
    if (!page_open(NULL) || !sheet_new(size[i].w, size[i].h, sp.paper % PAPER_CLEAR)) { back(); return; }
    redraw_all();
}

static void thrown(int i)
{
    if (i != 0) return;
    dirty = false;
    if (job != JOB_PAGE) back();
    else { paint_job.changed = false; back(); }
}

static void chosen(int i)
{
    static const char *items[8];
    switch (i)
    {
    case 0: back(); break;
    case 1:
        items[0] = TX("흰 종이", "White"); items[1] = TX("미색 종이", "Cream"); items[2] = TX("줄 공책", "Lined");
        items[3] = TX("모눈종이", "Grid"); items[4] = TX("갈색 종이", "Kraft"); items[5] = TX("검은 종이", "Black");
        items[6] = TX("칠판", "Blackboard");
        if (job == JOB_STAMP) { toast(TX("도장은 종이가 없어요", "Stamps have no paper")); break; }
        ask(TX("종이", "Paper"), items, 7, papers);
        break;
    case 2:
        items[0] = cv->active ? TX("아래층에 그리기", "Draw on lower") : TX("위층에 그리기", "Draw on upper");
        items[1] = cv->visible & 2 ? TX("위층 숨기기", "Hide upper") : TX("위층 보이기", "Show upper");
        items[2] = cv->visible & 1 ? TX("아래층 숨기기", "Hide lower") : TX("아래층 보이기", "Show lower");
        items[3] = TX("한 층으로 합치기", "Merge both");
        items[4] = trace ? TX("밑그림 치우기", "Remove the photo") : TX("사진 대고 그리기", "Trace a photo");
        items[5] = trace ? TX("밑그림 합치기", "Merge the photo") : TX("사진을 그림으로", "Photo as picture");
        ask(ON_DSI ? TX("레이어와 사진", "Layers and photo") : TX("레이어", "Layers"), items, ON_DSI ? 6 : 4, layers);
        break;
    case 3:
        items[0] = mirror ? TX("좌우 대칭 끄기", "Symmetry off") : TX("좌우 대칭 켜기", "Symmetry on");
        items[1] = sp.grid ? TX("격자 끄기", "Grid off") : TX("격자 켜기", "Grid on");
        ask(TX("대칭과 격자", "Symmetry and grid"), items, 2, aids);
        break;
    case 4:
        items[0] = TX("좌우 뒤집기", "Mirror"); items[1] = TX("위아래 뒤집기", "Upside down");
        items[2] = TX("이 층 지우기", "Clear layer"); items[3] = TX("모두 지우기", "Clear all");
        ask(TX("뒤집기와 지우기", "Flip and clear"), items, 4, turns);
        break;
    case 5: replay(); return;
    case 6:
        items[0] = TX("화면 크기", "Screen size"); items[1] = TX("긴 종이", "Tall sheet"); items[2] = TX("이 노래 표지", "Song cover");
        items[3] = TX("이 폴더 표지", "Folder cover"); items[4] = TX("도트 64 × 64", "Pixels 64 × 64"); items[5] = TX("도트 32 × 32", "Pixels 32 × 32");
        items[6] = TX("사진으로 노래 표지", "Song cover, photo"); items[7] = TX("사진으로 폴더 표지", "Folder cover, photo");
        if (job == JOB_STAMP || job == JOB_PAGE) { toast(TX("이 그림부터 마쳐 주세요", "Finish this one first")); break; }
        ask(TX("새 그림", "New picture"), items, ON_DSI ? 8 : 6, new_one);
        break;
    case 7:
        items[0] = TX("버리기", "Throw away"); items[1] = TX("더 그리기", "Keep drawing");
        if (!dirty) back();
        else ask(TX("저장하지 않고 닫을까요?", "Close without saving?"), items, 2, thrown);
        break;
    }
    all_view = true;
}

static void menu(void)
{
    static const char *items[8];
    items[0] = TX("저장하고 닫기", "Save and close");
    items[1] = TX("종이 바꾸기", "Paper");
    items[2] = ON_DSI ? TX("레이어와 사진", "Layers, photo") : TX("레이어", "Layers");
    items[3] = TX("대칭과 격자", "Symmetry, grid");
    items[4] = TX("뒤집기와 지우기", "Flip and clear");
    items[5] = TX("그린 과정 보기", "See it drawn");
    items[6] = TX("새 그림", "New picture");
    items[7] = TX("그냥 닫기", "Just close");
    ask(job == JOB_STAMP ? TX("도장", "Stamp") : job == JOB_COVER ? TX("표지", "Cover") : TX("그림판", "Paint"), items, 8, chosen);
}

static void open_or_use(int t, int f)
{
    // A second tap on a tool in use opens its drawer.
    const bool in_use = tool == t && flyout != f;
    if (flyout == f) lay_flyout(F_NONE);
    else if (in_use) lay_flyout(f);
    else { pick_tool(t); if (flyout) lay_flyout(f); }
}

static void undo(bool forth)
{
    if (piece.on) { piece_drop(false); return; }
    if (forth ? canvas_redo(cv) : canvas_undo(cv)) { dirty = true; touched_at = ms(); }
}

static void flip_piece(void)
{
    for (int y = 0; y < piece.h; y++)
        for (int x = 0; x < piece.w / 2; x++)
        {
            uint16_t *a = piece.px + y * piece.w + x, *b = piece.px + y * piece.w + piece.w - 1 - x, t = *a;
            *a = *b; *b = t;
        }
}

static void piece_to_stamp(void)
{
    // Only what is painted, at most the size of a stamp.
    int x0 = piece.w, y0 = piece.h, x1 = 0, y1 = 0;
    for (int y = 0; y < piece.h; y++)
        for (int x = 0; x < piece.w; x++)
            if (piece.px[y * piece.w + x] & 0x8000)
            {
                if (x < x0) x0 = x;
                if (x >= x1) x1 = x + 1;
                if (y < y0) y0 = y;
                if (y >= y1) y1 = y + 1;
            }
    if (x1 <= x0) { toast(TX("빈 곳이에요", "Nothing there")); return; }
    int w = x1 - x0, h = y1 - y0, by = 1;
    while (w > STAMP_SIZE * by || h > STAMP_SIZE * by) by++;
    const int sw = w / by < 1 ? 1 : w / by, sh = h / by < 1 ? 1 : h / by;
    uint16_t *px = calloc(sw * sh, 2);
    if (!px) return;
    for (int y = 0; y < sh; y++)
        for (int x = 0; x < sw; x++) px[y * sw + x] = piece.px[(y0 + y * by) * piece.w + x0 + x * by];
    if (stamps_save(px, sw, sh, NULL)) { toast(TX("도장함에 넣었어요", "Kept in the stamp box")); box.page = 0; box.chosen = stamps_at(0); }
    else save_failed_notice();
    free(px);
}

static void event(int id)
{
    if (id == EV_MENU || id == B_MENU) { piece_put(); if (flyout) lay_flyout(F_NONE); menu(); return; }
    if (id == B_THIN || id == B_THICK)
    {
        const bool fine = id == B_THIN, same = tool == T_INK && is_thin(sp.ink) == fine;
        const int f = fine ? F_THIN : F_THICK;
        if (same) lay_flyout(flyout == f ? F_NONE : f);
        else { pick_ink(fine ? thin : thick); if (flyout) lay_flyout(f); }
    }
    else if (id == B_ERASE) open_or_use(T_ERASE, F_ERASE);
    else if (id == B_EXTRA) { if (tool >= T_FILL && tool <= T_HAND) lay_flyout(flyout == F_EXTRA ? F_NONE : F_EXTRA); else { pick_tool(extra); lay_flyout(F_EXTRA); } }
    else if (id == B_SHAPE) { if (tool != T_SHAPE) { pick_tool(T_SHAPE); lay_flyout(F_SHAPE); } else lay_flyout(flyout == F_SHAPE ? F_NONE : F_SHAPE); }
    else if (id == B_STAMP) { if (tool != T_STAMP) { pick_tool(T_STAMP); lay_flyout(F_STAMP); } else lay_flyout(flyout == F_STAMP ? F_NONE : F_STAMP); }
    else if (id >= B_TRAY && id < B_TRAY + 8)
    {
        if (tray == id - B_TRAY) lay_flyout(flyout == F_COLOR ? F_NONE : F_COLOR);
        else { tray = id - B_TRAY; take_color(sp.recent[tray]); if (tool == T_ERASE) pick_tool(T_INK); }
    }
    else if (id == B_UNDO) undo(false);
    else if (id == B_ZOOM) set_zoom(zoom == 8 ? 1 : zoom * 2);
    else if (id >= B_INK && id < B_INK + INK_COUNT) pick_ink(id - B_INK);
    else if (id >= B_TOOL && id < B_TOOL + 5) { extra = T_FILL + id - B_TOOL; pick_tool(extra); lay_flyout(F_NONE); }
    else if (id >= B_FORM && id < B_FORM + SHAPE_COUNT) { shape = id - B_FORM; pick_tool(T_SHAPE); }
    else if (id >= B_CRAYON && id < B_CRAYON + 16) take_color(palette16[id - B_CRAYON]);
    else if (id >= B_SHADE && id < B_SHADE + 8) take_color(id - B_SHADE < 4 ? shade(color(), (id - B_SHADE) * 6 - 24) : shade(color(), (id - B_SHADE) * 6 - 18));
    else if (id == B_PAGE_UP) { const int n = stamp_box_pages(&box); box.page = (box.page + 1) % n; }
    else if (id == B_PAGE_DOWN)
    {
        if (job == JOB_STAMP || job == JOB_PAGE) toast(TX("이 그림부터 마쳐 주세요", "Finish this one first"));
        else { visiting = true; on_leaving(no_visit); if (!go(STUDIO_STAMP, NULL)) no_visit(); }
    }
    else if (id == B_TIMES) times = times % 4 + 1;
    else if (id >= B_BOX) { if (stamp_box_event(&box, id - B_BOX)) pick_tool(T_STAMP); }
    else if (id == B_P_PUT) piece_put();
    else if (id == B_P_DROP) piece_drop(true);
    else if (id == B_P_SIZE) { piece.by = piece.by % 4 + 1; piece_lay(); }
    else if (id == B_P_FLIP) { flip_piece(); piece_lay(); }
    else if (id == B_P_STAMP) piece_to_stamp();
    else if (id == B_P_COPY)
    {
        // This one stays; the next one is in hand.
        uint16_t *px = malloc(piece.w * piece.h * 2);
        if (!px) return;
        memcpy(px, piece.px, piece.w * piece.h * 2);
        const int w = piece.w, h = piece.h, x = piece.x, y = piece.y, by = piece.by;
        piece_put();
        piece_take(px, w, h, x + 6, y + 6, false);
        piece.by = by;
        piece_lay();
    }
}

// ---------------------------------------------------------------------------
// The stylus

static void written(const char *text)
{
    if (!text || !*text) return;
    int w, h;
    uint16_t *px = text_pixels(text, FONT_16, color(), &w, &h);
    if (px) piece_take(px, w, h, mx0, my0 - 8, false);
}

static void lay_stamp(int x, int y)
{
    stamp_t p;
    canvas_revert(cv);
    if (stamps_get(box.chosen, &p, true)) canvas_paste(cv, p.px, p.w, p.h, x - p.w * times / 2, y - p.h * times / 2, times);
}

static int clamp(int v, int lo, int hi_) { return v < lo ? lo : v > hi_ ? hi_ : v; }

static void start(int sx, int sy)
{
    const int x = vx * 16 + sx / zoom, y = vy * 16 + sy / zoom, px = x >> 4, py = y >> 4;
    touched_at = ms();
    if (tool == T_HAND || (now() && key_at)) { mode = M_PAN; hx = sx; hy = sy; hvx = vx; hvy = vy; key_used = true; return; }
    if (piece.on)
    {
        if (px >= piece.x - 3 && px < piece.x + piece.w * piece.by + 3 && py >= piece.y - 3 && py < piece.y + piece.h * piece.by + 3)
        { mode = M_PIECE; hx = px - piece.x; hy = py - piece.y; }
        else { piece_put(); mode = M_SWALLOW; }
        return;
    }
    const bool on = px >= 0 && py >= 0 && px < cv->w && py < cv->h;
    const pen_t q = pen();
    switch (tool)
    {
    case T_INK: case T_ERASE:
        canvas_pen_down(cv, &q, x, y);
        mode = M_STROKE;
        dirty = true;
        break;
    case T_FILL:
        mode = M_SWALLOW;
        if (!on) break;
        canvas_begin(cv);
        canvas_fill(cv, px, py, color(), pump);
        canvas_end(cv);
        dirty = true;
        break;
    case T_PICK:
        mode = M_SWALLOW;
        if (!on) break;
        if (cv->flat[py * cv->w + px] & 0x8000) take_color(cv->flat[py * cv->w + px]);
        pick_tool(back_tool == T_PICK ? T_INK : back_tool);
        break;
    case T_SELECT:
        mode = M_MARQUEE;
        mx0 = mx1 = clamp(px, 0, cv->w); my0 = my1 = clamp(py, 0, cv->h);
        hx = mx0; hy = my0;
        break;
    case T_TEXT: mode = M_TEXT; mx0 = px; my0 = py; break;
    case T_SHAPE:
        mode = M_SHAPE;
        hx = px; hy = py;
        canvas_begin(cv);
        canvas_shape(cv, &q, shape, hx, hy, px, py);
        dirty = true;
        break;
    case T_STAMP:
        mode = M_STAMP;
        canvas_begin(cv);
        lay_stamp(px, py);
        dirty = true;
        break;
    }
}

static void move(int sx, int sy)
{
    const int x = vx * 16 + sx / zoom, y = vy * 16 + sy / zoom, px = x >> 4, py = y >> 4;
    switch (mode)
    {
    case M_STROKE: canvas_pen_move(cv, x, y); break;
    case M_PAN:
    {
        const int ox = vx, oy = vy;
        vx = hvx - (sx - hx) / (16 * zoom);
        vy = hvy - (sy - hy) / (16 * zoom);
        hold_view();
        if (vx != ox || vy != oy) all_view = all_show = true;
        break;
    }
    case M_MARQUEE:
    {
        const int cx = clamp(px, 0, cv->w), cy = clamp(py, 0, cv->h);
        mx0 = cx < hx ? cx : hx; mx1 = cx < hx ? hx : cx;
        my0 = cy < hy ? cy : hy; my1 = cy < hy ? hy : cy;
        all_view = true;
        break;
    }
    }
}

// Whole pictures laid down again: only for the last position of a frame.
static void follow(int sx, int sy)
{
    static int lx, ly;
    const int px = (vx * 16 + sx / zoom) >> 4, py = (vy * 16 + sy / zoom) >> 4;
    if (px == lx && py == ly) return;
    lx = px; ly = py;
    if (mode == M_PIECE) { piece.x = px - hx; piece.y = py - hy; piece_lay(); }
    if (mode == M_STAMP) lay_stamp(px, py);
    if (mode == M_SHAPE)
    {
        const pen_t q = {.ink = ink(), .size = size_of(ink()), .mirror = mirror, .color = color(), .seed = 77};
        canvas_revert(cv);
        canvas_shape(cv, &q, shape, hx, hy, px, py);
    }
}

static void finish(void)
{
    const int was = mode;
    mode = M_NONE;
    touched_at = ms();
    if (was == M_STROKE) canvas_pen_up(cv);
    if (was == M_SHAPE || was == M_STAMP) canvas_end(cv);
    if (was == M_TEXT) ask_text(TX("그림에 글자 넣기", "Words on the picture"), "", 60, TX("한 줄", "One line"), written);
    if (was == M_MARQUEE)
    {
        all_view = true;
        const int w = mx1 - mx0, h = my1 - my0;
        if (w < 3 || h < 3) return;
        uint16_t *px = big_alloc(w * h * 2);
        if (!px) return;
        canvas_cut(cv, px, mx0, my0, w, h, false);
        bool some = false;
        for (int i = 0; i < w * h && !some; i++) some = px[i] & 0x8000;
        if (!some) { free(px); toast(TX("이 층에는 그림이 없어요", "Nothing on this layer there")); return; }
        piece_take(px, w, h, mx0, my0, true);
    }
}

static bool input(const pad_t *p)
{
    const uint32_t hold = sp.left ? KEY_R : KEY_L;
    const uint32_t less = sp.left ? KEY_Y : KEY_LEFT, more = sp.left ? KEY_A : KEY_RIGHT, up = sp.left ? KEY_X : KEY_UP,
                   low = sp.left ? KEY_B : KEY_DOWN, near = sp.left ? KEY_UP : KEY_X, rub = sp.left ? KEY_LEFT : KEY_Y;
    pen_frame(p);
    // The hand key: held it moves the paper, twice it puts the tools away.
    static uint32_t tapped;
    if (p->down & hold) { key_at = ms() | 1; key_used = false; }
    if (key_at && !(p->held & hold))
    {
        if (!key_used && ms() - key_at < 350)
        {
            if (tapped && ms() - tapped < 500) { hidden = !hidden; flyout = F_NONE; hold_view(); redraw_all(); tapped = 0; }
            else tapped = ms();
        }
        key_at = 0;
    }
    pen_sample_t s;
    bool moved = false;
    static int lx, ly;
    while (pen_next(&s))
    {
        if (s.start)
        {
            if (mode != M_NONE) finish();
            const int y = fly_top(), py = s.y >> 4, px = s.x >> 4;
            if (py >= full_h()) mode = M_NONE;
            else if (flyout && py >= y)
            {
                if (size_y() >= 0 && py >= size_y() && px < 192) mode = M_SIZE;
                else if (flyout == F_COLOR && px >= FIELD_X) mode = M_FIELD;
            }
            else if (flyout) { lay_flyout(F_NONE); mode = M_SWALLOW; }
            else start(s.x, s.y);
        }
        else if (s.down) { move(s.x, s.y); moved = true; }
        lx = s.x; ly = s.y;
        if (!s.down && mode != M_NONE)
        {
            if (moved) follow(lx, ly);
            finish();
            return true;
        }
    }
    if (moved) follow(lx, ly);
    if (mode == M_SIZE && p->touch) slide(p);
    if (mode == M_FIELD && p->touch)
        take_color(field_at(clamp(p->x - FIELD_X - 1, 0, FIELD_W + 11), clamp(p->y - fly_top() - 5, 0, FIELD_H - 1)));
    if (mode == M_STROKE && !moved && ink() == INK_SPRAY) canvas_pen_rest(cv);
    if (mode != M_NONE) return true;
    // The first frames of a stroke have no sample yet; keep them from the buttons.
    if (p->touch && p->y < view_h()) return true;
    if (p->touch && flyout && p->tap && p->y < BAR &&
        ((flyout == F_COLOR && p->x >= FIELD_X) || (size_y() >= 0 && p->x < 192 && p->y >= size_y())))
        return true;
    if (key_at)
    {
        const int dx = ((p->rep & KEY_RIGHT) != 0) - ((p->rep & KEY_LEFT) != 0), dy = ((p->rep & KEY_DOWN) != 0) - ((p->rep & KEY_UP) != 0);
        if (!dx && !dy) return (p->down & hold) != 0;
        vx += dx * 32 / zoom; vy += dy * 32 / zoom;
        hold_view();
        all_view = all_show = key_used = true;
        return true;
    }
    if (p->down & KEY_B && !(sp.left && !flyout && !piece.on))
    {
        if (piece.on) { piece_drop(false); return true; }
        if (flyout) { lay_flyout(F_NONE); return true; }
        return false;
    }
    if (flyout || piece.on) return false;
    if (p->rep & less) { undo(false); return true; }
    if (p->rep & more) { undo(true); return true; }
    if (p->rep & up) { change_size(1); return true; }
    if (p->rep & low) { change_size(-1); return true; }
    if (p->down & near) { set_zoom(zoom == 8 ? 1 : zoom * 2); return true; }
    if (p->down & rub) { pick_tool(tool == T_ERASE ? back_tool : T_ERASE); return true; }
    return false;
}

static bool tick(void)
{
    static uint32_t said;
    bool again = box_more && flyout == F_STAMP;
    if (said_size != said && ms() >= said_size) { said = said_size; again = true; }
    if (dirty && mode == M_NONE && !piece.on && ms() - touched_at > 1500 && ms() - drafted > 20000 && saved_done != touched_at)
    {
        drafted = ms();
        saved_done = touched_at;
        draft();
    }
    return again;
}

static bool leave(void) { return looking || save(); }

const page_t page_paint = {.ko = "그림판", .en = "Paint", .open = page_open, .leave = leave, .close = page_close, .draw = draw,
                           .event = event, .input = input, .tick = tick, .draft = draft};
