// Photos, flipbooks and recordings from the DSi: looked at and listened to.
// One page for the three, in the place of photo.twl.c, flip.twl.c and
// voice.twl.c.
#include "ds.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <nds.h>
#include "../../arm9/source/studio/shell.h"
#include "../../arm9/source/studio/files.h"
#include "../../arm9/source/studio/icons.h"
#include "../../arm9/source/studio/cards.h"
#include "../../arm9/source/studio/flip_play.h"
#include "../../arm9/source/studio/photo_page.h"
#include "host.h"

enum { B_BEFORE = 1, B_RUN, B_AFTER, B_SONG, B_DROP };
enum { PHOTO_X = 11, PHOTO_Y = 16, SEEN_W = 234, SEEN_H = 176, FILM_W = 160, FILM_H = 120, FILM_X = 48, FILM_Y = 50 };
static struct {
    int kind, index;
    note_t note;
    char path[NOTE_PATH + 16];
    uint16_t *px;
    int w, h;
    bool film, running;
    uint32_t clock, last, turn, key;
} v = {.index = -1};

// The player shows a photo whole, with black beside it. For a place that is
// not quite 4:3 one that is comes first, and its edge is cut off.
bool photo_thumb(const char *path, uint16_t *px, int w, int h)
{
    const int fw = w * 3 < h * 4 ? (h * 4 + 2) / 3 : w, fh = w * 3 < h * 4 ? h : (w * 3 + 3) / 4;
    uint16_t *full = malloc(fw * fh * 2);
    const bool ok = full && host_jpeg(path, full, fw, fh);
    if (ok) for (int y = 0; y < h; y++) memcpy(px + y * w, full + (y + (fh - h) / 2) * fw + (fw - w) / 2, w * 2);
    free(full);
    return ok;
}
int photo_thumb_idle(const char *path, uint16_t *px, int w, int h) { return photo_thumb(path, px, w, h); }

static void drop(void)
{
    if (v.film) flip_play_close();
    free(v.px);
    v.px = NULL;
    v.film = v.running = false;
}

static bool still(void)
{
    const char *dot = strrchr(v.path, '.');
    if (dot && !strcasecmp(dot, ".jpg"))
    {
        v.w = SEEN_W; v.h = SEEN_H;
        v.px = malloc(v.w * v.h * 2);
        return v.px && host_jpeg(v.path, v.px, v.w, v.h);
    }
    drawing_t p;
    if (!drawing_read(v.path, &p, false)) return false;
    v.w = SEEN_W; v.h = p.h * SEEN_W / p.w;
    if (v.h > SEEN_H) { v.h = SEEN_H; v.w = p.w * SEEN_H / p.h; }
    v.px = v.w > 0 && v.h > 0 ? malloc(v.w * v.h * 2) : NULL;
    if (v.px) shrink(p.px, p.w, p.h, v.px, v.w, v.h, RGB(255, 255, 255));
    drawing_free(&p);
    return v.px != NULL;
}

static bool show(int index)
{
    const note_rec_t *r = notes_at(index);
    if (!r) return false;
    drop();
    v.index = index;
    v.key++;
    v.kind = r->kind;
    v.clock = v.turn = 0;
    v.last = ms();
    notes_path(r, v.path, sizeof(v.path));
    if (!notes_info(notes_name(r), &v.note)) memset(&v.note, 0, sizeof(v.note));
    v.note.kind = r->kind;
    v.note.date = r->date;
    bool ok = true;
    if (v.kind == NOTE_PHOTO) ok = still();
    else if (v.kind == NOTE_FLIP)
    {
        v.w = FILM_W; v.h = FILM_H;
        v.px = malloc(v.w * v.h * 2);
        ok = v.px && flip_play_open(v.path);
        v.film = v.running = ok;
        if (ok) flip_play_frame(0, v.px, v.w, v.w, v.h);
    }
    if (!ok) { free(v.px); v.px = NULL; toast(TX("열 수 없어요", "Cannot open it")); }
    redraw_all();
    return ok;
}

static int beside(int by)
{
    for (int i = v.index + by; i >= 0 && i < notes_count(); i += by)
        if (notes_at(i)->kind == v.kind && !(notes_at(i)->flags & NOTE_TRASHED)) return i;
    return -1;
}

static bool page_open(const char *arg)
{
    v.index = -1;
    const char *below = arg ? drawer_file(arg) : NULL;
    const int i = below ? notes_find(below) : -1;
    if (i < 0) { toast(TX("그 파일이 없어요", "The file is gone")); return false; }
    return show(i);
}

static bool mine(void)      // the player has this recording
{
    return now()->np.valid && !strcasecmp(now()->np.path, v.path);
}

static void play_draw(bool all)
{
    char line[48], a[16], b[16];
    if (all)
    {
        panel(TOP, 8, 40, 240, 146);
        const sprite_t *p = &icons[IC_VOICE];
        sprite_draw(TOP, p, 128 - p->w / 2, 62, 0);
        for (int i = 0; i < 37; i++)
        {
            const int h = 3 + (hi(v.key, i) >> 7) % 21;
            rect(TOP, 36 + i * 5, 118 - h / 2, 3, h, T->accent);
        }
    }
    const now_playing_t *np = &now()->np;
    const bool here = mine();
    const uint32_t len = here ? np->len_ms : 0, pos = here ? np->pos_ms : 0;
    fmt_time(a, sizeof(a), pos);
    fmt_time(b, sizeof(b), len);
    if (here) snprintf(line, sizeof(line), "%s / %s", a, b);
    else snprintf(line, sizeof(line), "%s", TX("듣기를 누르세요", "Press Play"));
    if (part(20, hs(3, line)))
    {
        fill(TOP, 9, 142, 238, 12, T->panel);
        rect(TOP, 9, 142, 238, 12, T->panel);
        label(TOP, 16, 142, 224, line, T->text, CENTER);
    }
    const int fill_w = len ? (int)((uint64_t)pos * 184 / len) : 0;
    if (part(21, fill_w))
    {
        rect(TOP, 36, 164, 184, 4, blend(T->panel, T->text, 60));
        if (fill_w) rect(TOP, 36, 164, fill_w > 184 ? 184 : fill_w, 4, T->accent);
    }
}

static void draw(bool all)
{
    char line[180], date[48];
    date_text(v.note.date, true, date, sizeof(date));
    if (v.kind == NOTE_PHOTO)
    {
        heading("", "");
        if (all && v.px)
        {
            rect(TOP, 0, PHOTO_Y, 256, SEEN_H, RGB(24, 24, 28));
            pixels_draw(TOP, v.px, v.w, v.w, v.h, (256 - v.w) / 2, PHOTO_Y + (SEEN_H - v.h) / 2);
        }
    }
    else
    {
        heading(kind_name(v.kind), date);
        if (v.kind == NOTE_VOICE) play_draw(all);
        else
        {
            if (all) panel(TOP, FILM_X - 6, FILM_Y - 6, FILM_W + 12, FILM_H + 12);
            if (part(22, v.turn) && v.px) pixels_draw(TOP, v.px, v.w, v.w, v.h, FILM_X, FILM_Y);
        }
    }
    title(kind_name(v.kind));
    const char *said = v.kind == NOTE_PHOTO ? saying() : NULL;
    if (part(23, hs(hs(5, said), date)))
    {
        fill(BOT, 0, 26, 256, 16, T->bg);
        label(BOT, 10, 29, 236, said ? said : date, T->text, CENTER);
    }
    snprintf(line, sizeof(line), !*v.note.title ? "%s" : *v.note.artist ? "♪ %s · %s" : "♪ %s",
             *v.note.title ? v.note.title : TX("노래 없이 조용할 때", "A quiet moment, no music"), v.note.artist);
    if (part(24, hs(5, line)))
    {
        fill(BOT, 0, 44, 256, 16, T->bg);
        label(BOT, 10, 46, 236, line, T->sub, CENTER);
    }
    const char *before = TX("이전", "Previous"), *after = TX("다음", "Next");
    if (v.kind == NOTE_PHOTO)
    {
        btn(B_BEFORE, 6, 70, 119, 40, false, before);
        btn(B_AFTER, 131, 70, 119, 40, false, after);
    }
    else
    {
        const bool on = v.kind == NOTE_FLIP ? v.running : mine() && now()->np.state == PS_PLAYING;
        btn(B_BEFORE, 6, 70, 78, 40, false, before);
        btn(B_RUN, 89, 70, 78, 40, on, on ? TX("멈춤", "Pause") : TX("재생", "Play"));
        btn(B_AFTER, 172, 70, 78, 40, false, after);
    }
    btn(B_SONG, 6, 124, 119, 32, false, TX("노래 듣기", "Play the song"));
    btn(B_DROP, 131, 124, 119, 32, false, TX("휴지통에", "To the bin"));
}

static void event(int id)
{
    if (id == B_BEFORE || id == B_AFTER)
    {
        // The list has the newest first.
        const int i = beside(id == B_BEFORE ? 1 : -1);
        if (i >= 0) show(i);
        else toast(id == B_BEFORE ? TX("가장 오래된 것이에요", "This is the oldest") : TX("가장 새것이에요", "This is the newest"));
    }
    else if (id == B_RUN && v.kind == NOTE_FLIP) v.running = !v.running && v.film;
    else if (id == B_RUN)
    {
        if (mine() && now()->np.state != PS_STOPPED) host_toggle();
        else if (!host_play(v.path, 0)) toast(TX("재생할 수 없어요", "Cannot play it"));
    }
    else if (id == B_SONG) note_follow(&v.note);
    else if (id == B_DROP)
    {
        char file[NOTE_PATH];
        snprintf(file, sizeof(file), "%s", notes_name(notes_at(v.index)));
        drop();
        if (!notes_trash(file, clock_minutes())) { save_failed_notice(); show(notes_find(file)); return; }
        toast(TX("휴지통에 넣었어요", "Moved to the bin"));
        back();
    }
}

static bool input(const pad_t *p)
{
    if (focus() >= 0) return false;
    if (p->down & KEY_LEFT) event(B_BEFORE);
    else if (p->down & KEY_RIGHT) event(B_AFTER);
    else if ((p->down & KEY_A) && v.kind != NOTE_PHOTO) event(B_RUN);
    else return false;
    return true;
}

static bool tick(void)
{
    const uint32_t t = ms();
    if (v.film && v.running)
    {
        v.clock += t - v.last;
        if (flip_play_frame(v.clock, v.px, v.w, v.w, v.h)) { v.turn++; v.last = t; return true; }
    }
    v.last = t;
    static uint32_t second;
    if (v.kind != NOTE_VOICE || t - second < 250) return false;
    second = t;
    return true;
}

#define PAGE(name, a, b) const page_t name = {.ko = a, .en = b, .open = page_open, .close = drop, .draw = draw, .event = event, \
                                              .input = input, .tick = tick}
PAGE(page_voice, "녹음", "Voice");
PAGE(page_photo, "스티커 사진", "Sticker photo");
PAGE(page_flip, "플립북", "Flipbook");
