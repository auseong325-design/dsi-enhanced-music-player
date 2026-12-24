// The stamp box: small pictures to press onto notes, drawings, diary pages
// and photos. Own ones are plain PNG files, so a computer can add some.
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <nds.h>
#include "shell.h"
#include "files.h"
#include "icons.h"
#include "stamp.h"
#include "paint.h"

enum { NAME = 48, HELD = 36 };
static char (*names)[NAME];
static int own;
static struct { int stamp, w, h; uint16_t *px; uint32_t used; } held[HELD];
static uint32_t clock_used;

static const char *folder(const char *name)
{
    static char path[96];
    snprintf(path, sizeof(path), "%s" DRAWER "Stickers%s%s", card(), *name ? "/" : "", name);
    return path;
}

static int by_name(const void *a, const void *b) { return strcasecmp(a, b); }

bool stamps_open(void)
{
    if (!names && !(names = malloc(STAMPS_OWN * NAME))) return false;
    own = 0;
    for (int i = 0; i < HELD; i++) { free(held[i].px); held[i].px = NULL; held[i].stamp = -1; }
    DIR *d = opendir(folder(""));
    if (!d) return true;
    const struct dirent *e;
    while (own < STAMPS_OWN && (e = readdir(d)))
    {
        const char *dot = strrchr(e->d_name, '.');
        if (e->d_name[0] == '.' || !dot || strcasecmp(dot, ".png") || strlen(e->d_name) >= NAME) continue;
        strcpy(names[own++], e->d_name);
    }
    closedir(d);
    qsort(names, own, NAME, by_name);
    return true;
}

void stamps_free(void)
{
    for (int i = 0; i < HELD; i++) { free(held[i].px); held[i].px = NULL; held[i].stamp = -1; }
    free(names);
    names = NULL;
    own = 0;
}

int stamps_count(void) { return own + ST_COUNT; }
int stamps_at(int place) { return place < own ? ST_COUNT + own - 1 - place : place - own; }
bool stamps_own(int stamp) { return stamp >= ST_COUNT && stamp < ST_COUNT + own; }
const char *stamps_path(int stamp) { return stamps_own(stamp) ? folder(names[stamp - ST_COUNT]) : NULL; }

bool stamps_get(int stamp, stamp_t *out, bool load)
{
    if (stamp < 0 || stamp >= stamps_count()) return false;
    int slot = 0;
    for (int i = 0; i < HELD; i++)
    {
        if (held[i].px && held[i].stamp == stamp)
        {
            held[i].used = ++clock_used;
            *out = (stamp_t){held[i].w, held[i].h, held[i].px};
            return out->w > 0;
        }
        if (!held[i].px || (held[slot].px && held[i].used < held[slot].used)) slot = i;
    }
    if (stamp >= ST_COUNT && !load) return false;
    free(held[slot].px);
    held[slot].px = NULL;
    int w = 0, h = 0;
    uint16_t *px = NULL;
    if (stamp < ST_COUNT)
    {
        const sprite_t *s = &stamps[stamp];
        w = s->w; h = s->h;
        if (!(px = malloc(w * h * 2))) return false;
        for (int i = 0; i < w * h; i++) px[i] = sprite_color(s->px[i]);
    }
    else
    {
        drawing_t p;
        if (drawing_read(stamps_path(stamp), &p, false))
        {
            w = p.w; h = p.h;
            // A larger picture from a computer comes in at the size of a stamp.
            if (w > STAMP_SIZE || h > STAMP_SIZE)
            {
                if (w >= h) { h = h * STAMP_SIZE / w; w = STAMP_SIZE; }
                else { w = w * STAMP_SIZE / h; h = STAMP_SIZE; }
                if (w < 1) w = 1;
                if (h < 1) h = 1;
            }
            px = malloc(w * h * 2);
            for (int y = 0; px && y < h; y++)
                for (int x = 0; x < w; x++) px[y * w + x] = p.px[(y * 2 + 1) * p.h / (h * 2) * p.w + (x * 2 + 1) * p.w / (w * 2)];
            drawing_free(&p);
        }
        // A file that is no picture keeps its place empty and is not read again.
        if (!px) { w = h = 0; if (!(px = malloc(2))) return false; }
    }
    held[slot].stamp = stamp;
    held[slot].w = w; held[slot].h = h;
    held[slot].px = px;
    held[slot].used = ++clock_used;
    *out = (stamp_t){w, h, px};
    return w > 0;
}

bool stamps_save(const uint16_t *px, int w, int h, const char *path)
{
    char fresh[96];
    if (!path)
    {
        if (own >= STAMPS_OWN) { errno = ENOSPC; return false; }
        char top[32];
        snprintf(top, sizeof(top), "%s" DRAWER, card());
        top[strlen(top) - 1] = 0;
        mkdir(top, 0777);
        mkdir(folder(""), 0777);
        // The highest number so far plus one: the newest stays first.
        int n = 0;
        if (!names) stamps_open();
        for (int i = 0; i < own; i++) { int k; if (sscanf(names[i], "stamp-%d", &k) == 1 && k > n) n = k; }
        do
        {
            char name[24];
            snprintf(name, sizeof(name), "stamp-%03d.png", ++n);
            snprintf(fresh, sizeof(fresh), "%s", folder(name));
        }
        while (file_there(fresh) && n < 9999);
        path = fresh;
    }
    png_page_t p = {.w = w, .h = h, .px = px};
    if (!drawing_write(path, &p)) return false;
    return stamps_open();
}

// ---------------------------------------------------------------------------
// The box

int stamp_box_pages(const stamp_box_t *b)
{
    int n = b->cols * b->rows;
    return (stamps_count() + n - 1) / n;
}

static void cell_picture(const stamp_t *p, int x, int y, int cell)
{
    int by = 1;
    while (p->w / by > cell + 1 || p->h / by > cell + 1) by++;
    const int w = p->w / by, h = p->h / by, x0 = x + (cell - w) / 2, y0 = y + (cell - h) / 2;
    gfx_dirty(BOT, x, y, cell, cell);
    uint16_t *fb = utext_fb(BOT);
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++)
        {
            const uint16_t v = p->px[j * by * p->w + i * by];
            const int px = x0 + i, py = y0 + j;
            if ((v & 0x8000) && px > x && px < x + cell - 1 && py > y && py < y + cell - 1) fb[py * 256 + px] = v;
        }
}

bool stamp_box_draw(stamp_box_t *b, int id)
{
    const int n = b->cols * b->rows, pages = stamp_box_pages(b);
    if (b->page >= pages) b->page = pages - 1;
    if (b->page < 0) b->page = 0;
    int reads = 1;
    bool more = false;
    for (int i = 0; i < n; i++)
    {
        const int place = b->page * n + i, x = b->x + i % b->cols * b->cell, y = b->y + i / b->cols * b->cell;
        const int k = place < stamps_count() ? stamps_at(place) : -1;
        stamp_t p = {0, 0, NULL};
        bool there = k >= 0 && stamps_get(k, &p, false);
        if (k >= 0 && !there && !p.px && reads) { reads--; there = stamps_get(k, &p, true); }
        if (k >= 0 && !there && !p.px) more = true;
        if (k >= 0) zone(id + i, x, y, b->cell - 1, b->cell - 1);
        const bool on = k >= 0 && (k == b->chosen), at = focus() == id + i || pressed(id + i);
        // Slots of the box follow those of the page (20 .. 47 at most 28).
        if (!part(18 + i, hi(hi(hi(b->page, k), on | at << 1 | there << 2), stamps_count()))) continue;
        const uint16_t line = on || at ? T->accent : blend(T->line, T->text, 50);
        rect(BOT, x, y, b->cell - 1, b->cell - 1, line);
        rect(BOT, x + 1, y + 1, b->cell - 3, b->cell - 3, on ? blend(T->panel, T->accent, 60) : T->panel);
        if (on) { rect(BOT, x + 1, y + 1, b->cell - 3, 1, line); rect(BOT, x + 1, y + b->cell - 3, b->cell - 3, 1, line);
                  rect(BOT, x + 1, y + 1, 1, b->cell - 3, line); rect(BOT, x + b->cell - 3, y + 1, 1, b->cell - 3, line); }
        if (there) cell_picture(&p, x, y, b->cell - 1);
    }
    return more;
}

bool stamp_box_event(stamp_box_t *b, int k)
{
    const int place = b->page * b->cols * b->rows + k;
    if (k < 0 || k >= b->cols * b->rows || place >= stamps_count()) return false;
    b->chosen = stamps_at(place);
    return true;
}

// ---------------------------------------------------------------------------
// The page where stamps are made

enum { CELL = 40, B_EDIT, B_DROP, B_BACK, B_NEXT };
static stamp_box_t box = {.x = 5, .y = 25, .cols = 7, .rows = 4, .cell = 35};
static bool more;
static uint32_t shown;

static bool page_open(const char *arg)
{
    if (!stamps_open()) return false;
    // What was just drawn is chosen.
    if (paint_job.kind == JOB_STAMP && paint_job.changed && !*paint_job.path && own) { box.page = 0; box.chosen = stamps_at(0); }
    paint_job_free();
    if (box.chosen >= stamps_count()) box.chosen = stamps_at(0);
    shown++;
    return true;
}

static void page_close(void) { stamps_free(); }

static void draw(bool all)
{
    char n[32];
    snprintf(n, sizeof(n), TX("내 도장 %d개", "%d of mine"), own);
    heading(TX("도장함", "Stamp box"), n);
    more = stamp_box_draw(&box, 0);
    stamp_t p;
    if (part(1, hi(hi(hi(1, box.chosen), shown), stamps_count())) || all)
    {
        fill(TOP, 0, 38, 256, 154, T->bg);
        panel(TOP, 8, 40, 240, 146);
        if (stamps_get(box.chosen, &p, true))
        {
            int by = 1;
            while ((by + 1) * p.w <= 200 && (by + 1) * p.h <= 116) by++;
            const int x = 128 - p.w * by / 2, y = 104 - p.h * by / 2;
            for (int j = 0; j < p.h; j++)
                for (int i = 0; i < p.w; i++)
                    if (p.px[j * p.w + i] & 0x8000) rect(TOP, x + i * by, y + j * by, by, by, p.px[j * p.w + i]);
            snprintf(n, sizeof(n), "%d × %d", p.w, p.h);
            label(TOP, 16, 167, 224, n, T->sub, CENTER);
        }
    }
    const int pages = stamp_box_pages(&box);
    btn(B_BACK, 6, 171, 26, 18, false, "◀");
    btn(B_NEXT, 78, 171, 26, 18, false, "▶");
    snprintf(n, sizeof(n), "%d/%d", box.page + 1, pages);
    if (part(2, hs(3, n)) || all) { fill(BOT, 33, 171, 44, 18, T->bg); label(BOT, 33, 174, 44, n, T->sub, CENTER); }
    btn(B_EDIT, 110, 171, 80, 18, false, stamps_own(box.chosen) ? TX("고치기", "Edit") : TX("베껴 그리기", "Copy"));
    btn(B_DROP, 194, 171, 56, 18, false, TX("버리기", "Bin it"));
}

static bool draw_one(int stamp, int size)
{
    paint_job_free();
    stamp_t p = {size, size, NULL};
    if (stamp >= 0 && !stamps_get(stamp, &p, true)) return false;
    int w = p.w, h = p.h;
    if (stamp >= 0 && !stamps_own(stamp)) { w = (w + 7) & ~7; h = (h + 7) & ~7; }
    if (w < 8) w = 8;
    if (h < 8) h = 8;
    paint_job.layer[0] = calloc(w * h, 2);
    paint_job.layer[1] = calloc(w * h, 2);
    if (!paint_job.layer[0] || !paint_job.layer[1]) { paint_job_free(); return false; }
    if (p.px)
        for (int y = 0; y < p.h; y++)
            for (int x = 0; x < p.w; x++) paint_job.layer[0][(y + (h - p.h) / 2) * w + x + (w - p.w) / 2] = p.px[y * p.w + x];
    paint_job.kind = JOB_STAMP;
    paint_job.w = w; paint_job.h = h;
    paint_job.paper = PAPER_CLEAR;
    if (stamps_own(stamp)) snprintf(paint_job.path, sizeof(paint_job.path), "%s", stamps_path(stamp));
    if (go(STUDIO_PAINT, "@job")) return true;
    paint_job_free();
    return false;
}

static const uint8_t sizes[] = {16, 24, 32, 40, 48, 64};
static void sized(int i)
{
    if (i == 6 && ON_DSI) stamp_photo();
    else if (i >= 0) draw_one(-1, sizes[i]);
}

void stamp_made(void)
{
    box.page = 0;
    box.chosen = stamps_at(0);
    shown++;
    toast(TX("도장함에 넣었어요", "Kept in the stamp box"));
}

static void fresh_one(void)
{
    static const char *items[] = {"16 × 16", "24 × 24", "32 × 32", "40 × 40", "48 × 48", "64 × 64", NULL};
    items[6] = TX("사진에서 오리기", "Cut from a photo");
    ask(TX("새 도장의 크기", "Size of the stamp"), items, 6 + ON_DSI, sized);
}

static void event(int id)
{
    if (id == EV_ACTION || id == EV_MENU) fresh_one();
    else if (id == B_BACK || id == B_NEXT)
    {
        const int pages = stamp_box_pages(&box);
        box.page = (box.page + (id == B_NEXT ? 1 : pages - 1)) % pages;
        shown++;
    }
    else if (id == B_EDIT) draw_one(box.chosen, 0);
    else if (id == B_DROP)
    {
        if (!stamps_own(box.chosen)) { toast(TX("처음부터 있던 도장이에요", "This one came with the box")); return; }
        char path[128];
        snprintf(path, sizeof(path), "%s", stamps_path(box.chosen));
        if (!studio_trash(path)) { save_failed_notice(); return; }
        stamps_open();
        box.chosen = stamps_at(0);
        toast(TX("휴지통에 넣었어요", "Moved to the bin"));
        shown++;
    }
    else if (stamp_box_event(&box, id)) shown++;
}

static bool tick(void) { return more; }

const page_t page_stamp = {.ko = "도장", .en = "Stamps", .action_ko = "새 도장", .action_en = "New", .open = page_open,
                           .close = page_close, .draw = draw, .event = event, .tick = tick};
