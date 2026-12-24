// Drawer/ as the DSi edition keeps it, on the host and with its own code.
//   write ROOT   a memo, notes for two songs, a picture with two layers and its
//                drawing history, and a file in the bin
//   check ROOT   reads everything there and prints a line for each file. Fails
//                if a picture is damaged, does not look like its layers, or
//                does not come out the same when it is drawn again.
#include "../../studio.twl/canvas.h"
#include "../../studio.twl/notes.h"
#include "../../studio.twl/pack.h"
#include "../../studio.twl/trail.h"
#include "storage.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum { W = 256, H = 192, NOTE_W = 192, NOTE_H = 144, ROOM = 256 << 10 };

size_t music_inflate_work(void);
size_t music_inflate(void *work, const uint8_t *src, size_t len, uint8_t *dst, size_t cap, bool zlib);
static size_t inflate(void *work, const uint8_t *src, size_t len, uint8_t *dst, size_t cap, bool zlib)
{
    memset(work, 0, music_inflate_work());
    return music_inflate(work, src, len, dst, cap, zlib);
}

typedef struct { uint8_t *data; size_t n, cap; } buffer_t;
static bool sink(void *ctx, const void *data, size_t n)
{
    buffer_t *b = ctx;
    if (b->n + n > b->cap) b->data = realloc(b->data, b->cap = (b->n + n) * 2);
    memcpy(b->data + b->n, data, n);
    b->n += n;
    return true;
}

static canvas_t *sheet(int w, int h, void **mem)
{
    canvas_t *c = calloc(1, sizeof(*c));
    *mem = aligned_alloc(16, (canvas_bytes(w, h, 2) + 65536 + 15) & ~(size_t)15);
    assert(canvas_init(c, *mem, w, h, 2, (uint8_t *)*mem + canvas_bytes(w, h, 2), 65536));
    canvas_wipe(c, PAPER_WHITE);
    return c;
}

static uint32_t digest(const void *data, size_t n)
{
    uint32_t h = 2166136261u;
    for (const uint8_t *p = data; n--; p++) h = (h ^ *p) * 16777619;
    return h;
}

// ---- write
static void put(note_t *n, uint32_t when, const char *extension, const void *data, size_t size)
{
    char path[256];
    n->date = when;
    assert(notes_name_new(when, extension, n->file));
    snprintf(path, sizeof(path), "%s" DRAWER "%s", notes_root(), n->file);
    assert(store_replace(path, data, size) && notes_put(n));
}

static void draw(note_t *n, uint32_t when, int w, int h, int ink, bool history)
{
    static pack_t pack;
    static uint8_t tracks[ROOM];
    static uint16_t thumb[THUMB_W * THUMB_H];
    void *mem;
    canvas_t *c = sheet(w, h, &mem);
    if (n->kind == NOTE_STICKY) canvas_wipe(c, PAPER_CLEAR);
    trail_t t;
    if (history) trail_start(&t, c, tracks, ROOM, 0);
    for (int i = 0; i < 10; i++)
    {
        c->active = i & 1;
        pen_t pen = {.ink = (ink + i) % INK_ERASER, .size = 3 + i, .color = 0x8000 | (i * 2713 & 0x7fff), .seed = 77 + i};
        canvas_pen_down(c, &pen, (20 + i * 3) * 16, (15 + i * 12) * 16);
        for (int k = 1; k < 30; k++) canvas_pen_move(c, (20 + i * 3 + k * (w - 60) / 30) * 16, (15 + i * 12 + (k * k / 30) % 25) * 16);
        canvas_pen_up(c);
    }
    png_thumb(c->flat, w, h, thumb);
    png_page_t p = {.w = w, .h = h, .px = n->kind == NOTE_STICKY ? c->layer[0] : c->flat, .layer = {c->layer[0], c->layer[1]},
                    .count = 2, .active = c->active, .paper = c->paper, .mark = n->color, .thumb = thumb,
                    .trail = history ? tracks : NULL, .trail_bytes = history ? t.at : 0};
    buffer_t b = {0};
    assert(png_write(&pack, &p, sink, &b, NULL));
    put(n, when, "png", b.data, b.n);
    free(b.data); free(mem); free(c);
}

static void write_card(void)
{
    const uint32_t day = notes_minutes(2026, 10, 1, 20, 0);
    note_t memo = {.kind = NOTE_TEXT};
    put(&memo, day, "txt", "다른 기기에서 쓴 메모\n둘째 줄", strlen("다른 기기에서 쓴 메모\n둘째 줄"));
    note_t typed = {.kind = NOTE_STICKY, .pin = PIN_SONG, .color = 2, .at = TIME_UNKNOWN, .len = 10,
                    .song = "Music/Album/01 Tone A.mp3", .title = "첫 번째 곡", .artist = "테스트 악단"};
    put(&typed, day + 1, "txt", "이 노래 좋아요", strlen("이 노래 좋아요"));
    note_t drawn = {.kind = NOTE_STICKY, .pin = PIN_SONG, .color = 1, .at = 2000, .len = 6,
                    .song = "Music/Album/02 Tone B.mp3", .title = "Second", .artist = "Test"};
    draw(&drawn, day + 2, NOTE_W, NOTE_H, INK_PEN, false);
    note_t picture = {.kind = NOTE_PAINT};
    draw(&picture, day + 3, W, H, INK_PENCIL, true);
    note_t gone = {.kind = NOTE_TEXT};
    put(&gone, day + 4, "txt", "버린 메모", strlen("버린 메모"));
    assert(notes_trash(gone.file, day + 5));
}

// ---- check
// more: the page shows more than its layers, as a note on its paper or the diary does.
static bool picture(uint8_t *file, size_t size, bool more)
{
    png_info_t info;
    if (!png_info(file, size, &info) || info.w > 512 || info.h > 512) { printf("no PNG"); return false; }
    printf("%dx%d layers %d paper %d ", info.w, info.h, info.layers, info.paper);
    const size_t px = (size_t)info.w * info.h;
    uint8_t *two = malloc(size), *raw = malloc(png_raw_bytes(&info));
    uint16_t *seen = malloc(px * 2), *layers = malloc(px * 4);
    void *work = malloc(music_inflate_work()), *mem = NULL, *mem2 = NULL;
    memcpy(two, file, size);
    bool ok = png_read(two, size, &info, inflate, work, raw, seen);
    if (!ok) printf("damaged ");
    if (ok && info.layers == 2)
    {
        canvas_t *c = sheet(info.w, info.h, &mem), *again = sheet(info.w, info.h, &mem2);
        uint8_t *tracks = malloc(ROOM);
        memcpy(two, file, size);
        if ((ok = png_read_layers(two, size, &info, inflate, work, layers)))
        {
            memcpy(c->layer[0], layers, px * 2);
            memcpy(c->layer[1], layers + px, px * 2);
            canvas_paper(c, info.paper);
            canvas_flatten(c, 0, 0, info.w, info.h);
            printf("digest %08x ", digest(layers, px * 4));
            int other = 0;
            for (size_t i = 0; i < px && !more; i++) other += (seen[i] ^ c->flat[i]) & 0x7fff ? 1 : 0;
            if (other) { printf("%d pixels unlike the layers ", other); ok = false; }
            const uint32_t n = png_read_trail(two, size, &info, inflate, work, tracks, ROOM);
            static replay_t r;
            if (n && (ok &= replay_open(&r, tracks, n)))
            {
                while (replay_run(&r, again, 5000, NULL)) {}
                printf("steps %d ", r.steps);
                if (memcmp(again->layer[0], layers, px * 2) || memcmp(again->layer[1], layers + px, px * 2)) { printf("drawn differently "); ok = false; }
            }
            else printf(n ? "bad history " : "no history ");
        }
        else printf("no layers ");
        free(tracks); free(c); free(again); free(mem); free(mem2);
    }
    free(two); free(raw); free(seen); free(layers); free(work);
    return ok;
}

static bool check_card(void)
{
    static const char *const kinds[NOTE_KINDS] = {"memo", "sticky", "paint", "diary", "flip", "voice", "photo", "other"};
    bool all = true;
    for (int i = 0; i < notes_count(); i++)
    {
        const note_rec_t *r = notes_at(i);
        char path[256];
        size_t size;
        note_t n = {0};
        notes_path(r, path, sizeof(path));
        uint8_t *file = store_read_file(path, 1 << 20, &size);
        const bool listed = notes_info(notes_name(r), &n);
        printf("%s\t%s\t%s\t%d\t%d\t%s\t", notes_name(r), kinds[r->kind], r->flags & NOTE_TRASHED ? "bin" : listed ? "listed" : "found",
               n.pin, n.pin ? (int)n.at : -1, n.song);
        bool ok = file && size;
        if (ok && strstr(path, ".png")) ok = picture(file, size, r->kind == NOTE_STICKY || r->kind == NOTE_DIARY);
        else if (ok && strstr(path, ".txt"))
            for (size_t k = 0; k < size; k++) putchar(file[k] < ' ' ? '|' : file[k]);
        printf("\t%s\n", ok ? "ok" : "BAD");
        all &= ok;
        free(file);
    }
    return all;
}

int main(int argc, char **argv)
{
    if (argc != 3 || chdir(argv[2])) return 2;
    if (!strcmp(argv[1], "write")) { notes_open("./"); write_card(); }     // a root is short on the console
    notes_open("./");
    while (notes_scan()) {}
    const bool ok = check_card();
    notes_close();
    return ok ? 0 : 1;
}
