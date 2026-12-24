// The words of the song that plays, timed line by line while it is heard.
// A time is the audible position at the moment the key went down: the same
// clock the player's lyrics follow (now_playing_t.source_ms).
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <nds.h>
#include "shell.h"
#include "cards.h"
#include "files.h"
#include "letters.h"
#include "list.h"
#include "sync_list.h"
#include "tape_art.h"
#include "../audio_out.h"
#include "../media.h"
#include "../player.h"
#include "../storage.h"
#ifdef MUSIC_USB
#include "../../../experiments/usb/pico.h"
#endif

enum { EDIT, PICK, WRITE };
enum { B_NOW = 1, B_LESS, B_MORE, B_PREV, B_NEXT, B_ERASE, B_SEEK, B_PAUSE, B_RUN, B_MENU };
enum { ROWS = 7, ROW = 20, SOURCES = 300, SOURCE_ROWS = 7 };
enum { SLICE = 25, LEVELS = 200000, PEEK = 2400 };      // ms of one pixel of the strip; pixels kept; frames read at once
enum { STRIP_X = 7, STRIP_W = 242, HEAD = 145 };        // where the present is on the strip

typedef struct { char *file; int16_t note; bool read; char label[72]; } source_t;

static struct {
    int view, cur;
    sync_t s, other;            // other: the text looked at before it is taken
    char song[512], lrc[512], title[96];
    text_form_t form;
    bool backed_up;             // the original is safe, or there was none
    bool asked, run, ask_song;  // run: the lines follow the song
    uint32_t revision, edited, saved_draft;
    int repeat;
    uint8_t *level;
    int levels;
    uint32_t last_frame;        // cpuGetTiming of the last frame
    source_t *source;
    int sources, looked;
    list_t list;
    editor_t *ed;
    sync_result_t why;          // why the text looked at has no lines
    uint32_t returned;
    bool strip_back, lines_changed, returning;
    int16_t heard[PEEK * 2];
} *p;
static char path_a[512];

static void changed_now(void) { p->revision++; p->edited = ms(); }

// ---------------------------------------------------------------------------
// The song

static const now_playing_t *np(void) { return &now()->np; }
static bool here(void) { return p->song[0] && np()->valid && !strcmp(np()->path, p->song); }

// Absolute time in the file, as the lyrics count it.
static void seek_to(uint32_t source)
{
    const uint32_t start = np()->source_ms > np()->pos_ms ? np()->source_ms - np()->pos_ms : 0;
    player_seek_ms(source > start ? source - start : 0);
}

static void beside(const char *extension, char out[512])
{
    const char *dot = strrchr(p->song, '.'), *slash = strrchr(p->song, '/');
    const int n = dot && (!slash || dot > slash) ? (int)(dot - p->song) : (int)strlen(p->song);
    if (snprintf(out, 512, "%.*s%s", n, p->song, extension) >= 512) out[0] = 0;
}

static void song_begin(void)
{
    const now_playing_t *n = np();
    snprintf(p->song, sizeof(p->song), "%s", n->valid ? n->path : "");
    beside(".lrc", p->lrc);
    p->title[0] = 0;
    if (n->valid)
    {
        const char *name = strrchr(n->path, '/');
        clip_text(p->title, sizeof(p->title), *n->info.tags.title ? n->info.tags.title : name ? name + 1 : n->path);
    }
    free(p->level);
    p->level = NULL;
    p->levels = n->valid ? (n->source_ms - n->pos_ms + n->len_ms) / SLICE + 2 : 0;
    if (p->levels > LEVELS) p->levels = LEVELS;
    if (p->levels && (p->level = big_alloc(p->levels))) memset(p->level, 0, p->levels);
}

// Loudness of what is heard now, for the strip.
static void listen(void)
{
    static uint32_t last, before;
    if (!p->level || !here() || np()->state != PS_PLAYING || ms() - last < 45) return;
    last = ms();
    now_playing_t n;
    player_now(&n);
    if (!audio_peek_stereo(p->heard, PEEK)) return;
    const int each = PEEK / 2;
    for (int k = 0; k < 2; k++)
    {
        int peak = 0;
        for (int i = k * each * 2; i < (k + 1) * each * 2; i += 3)
        {
            const int v = p->heard[i] < 0 ? -p->heard[i] : p->heard[i];
            if (v > peak) peak = v;
        }
        const uint32_t at = n.source_ms / SLICE + k;
        if (at >= (uint32_t)p->levels) return;
        p->level[at] = 1 + (peak * 254 >> 15);
        // A slow frame leaves a gap: close it with what is on its sides.
        if (at > before && at - before <= 8)
            for (uint32_t i = before + 1; i < at; i++)
                if (!p->level[i]) p->level[i] = (p->level[before] + p->level[at]) / 2;
        before = at;
    }
}

// ---------------------------------------------------------------------------
// Files

static bool read_text(const char *path, sync_t *s, text_form_t *form, sync_result_t *why)
{
    size_t n;
    errno = 0;
    *why = SYNC_EMPTY;
    char *t = text_read(path, &n, form);
    if (!t)
    {
        if (errno == EFBIG) { *why = SYNC_LONG; return false; }
        // Mixed line ends and the like: read what can be read, as the player
        // does. The original stays behind as .bak.
        extern const uint16_t cp949_table[126 * 190];
        extern int music_lrc_decode(const void *, size_t, void *, size_t, const uint16_t *);
        t = store_read_file(path, 65536, &n);
        if (!t) return false;
        const int need = music_lrc_decode(t, n, NULL, 0, cp949_table);
        if (need < 0) { free(t); return false; }
        if (need)
        {
            char *u = malloc(need);
            const int got = u ? music_lrc_decode(t, n, u, need, cp949_table) : -1;
            free(t);
            if (got <= 0) { free(u); return false; }
            t = u;
            n = strnlen(t, got);
        }
        *form = (text_form_t){TEXT_UTF8, false};
    }
    *why = sync_read(s, t, n, pump);
    free(t);
    return *why == SYNC_OK;
}

static const char *reason(sync_result_t why)
{
    return why == SYNC_MANY ? TX("1,024줄까지 쓸 수 있어요", "Up to 1,024 lines") : why == SYNC_LONG ? TX("64 KB까지 쓸 수 있어요", "Up to 64 KB") :
          why == SYNC_MEMORY ? TX("메모리가 모자라요", "Not enough memory") : TX("읽을 글이 없어요", "Nothing to read there");
}

static void complain(sync_result_t why) { toast(reason(why)); }

static void lines_new(void)
{
    p->cur = 0;
    p->run = false;
    while (p->cur < p->s.count - 1 && p->s.line[p->cur].ms != SYNC_NONE) p->cur++;
    if (sync_timed(&p->s) == p->s.count) p->cur = 0;
    p->revision++;
    p->lines_changed = true;
}

static void word_answer(int choice)
{
    if (choice == 1) { sync_drop_words(&p->s); changed_now(); }
    if (choice == 2 || choice < 0) back();
}

static void words_warn(void)
{
    static const char *items[3];
    if (!p->s.words) return;
    items[0] = TX("줄과 함께 옮기기", "Move with the line");
    items[1] = TX("낱말 시각 버리기", "Drop the word times");
    items[2] = TX("그만두기", "Leave it");
    ask(TX("낱말마다 시각이 있어요", "Words have times, too"), items, 3, word_answer);
}

static void song_load(void)
{
    sync_result_t why = SYNC_EMPTY;
    sync_free(&p->s);
    song_begin();
    p->form = (text_form_t){TEXT_UTF8, false};
    p->backed_up = true;
    if (*p->song)
    {
        if (*p->lrc && file_there(p->lrc))
        {
            p->backed_up = false;
            if (!read_text(p->lrc, &p->s, &p->form, &why) && why != SYNC_EMPTY) complain(why);
        }
        if (!p->s.count)
        {
            beside(".txt", path_a);
            text_form_t form;
            if (*path_a && file_there(path_a)) read_text(path_a, &p->s, &form, &why);
        }
    }
    lines_new();
    p->asked = false;
    redraw_all();
}

typedef struct { char *p; size_t n, cap; } text_t;
static bool add_text(void *to, const void *data, size_t n)
{
    text_t *t = to;
    if (t->n + n + 1 > t->cap)
    {
        const size_t cap = (t->n + n + 1) * 3 / 2 + 1024;
        char *m = realloc(t->p, cap);
        if (!m) return false;
        t->p = m;
        t->cap = cap;
    }
    memcpy(t->p + t->n, data, n);
    t->n += n;
    t->p[t->n] = 0;
    return true;
}

static bool locked_card(void)
{
#ifdef MUSIC_USB
    if (pico_usb_reserved() && !strncmp(p->song, "fat:", 4)) return true;
#endif
    return false;
}

static bool write_lrc(void)
{
    text_t t = {0};
    if (!*p->lrc || locked_card()) { toast(TX("이 카드에는 쓸 수 없어요", "This card cannot be written")); return false; }
    const track_info_t *i = &np()->info;
    const uint32_t len = here() && np()->len_ms ? (np()->source_ms - np()->pos_ms + np()->len_ms) / 1000 : 0;
    const sync_song_t song = {p->title, here() ? i->tags.artist : "", here() ? i->tags.album : "", len};
    pump();
    if (!sync_write(&p->s, &song, add_text, &t)) { free(t.p); errno = ENOMEM; return save_failed_notice(); }
    if (t.n > SYNC_BYTES) { free(t.p); complain(SYNC_LONG); return false; }
    const bool first = !p->backed_up;
    if (first)
    {
        // The first original stays, once and for all.
        size_t n;
        snprintf(path_a, sizeof(path_a), "%s", p->lrc);
        if (strlen(path_a) + 5 < sizeof(path_a))
        {
            strcat(path_a, ".bak");
            if (!file_there(path_a))
            {
                char *old = store_read_file(p->lrc, 1 << 20, &n);
                const bool ok = old && store_create(path_a, old, n);
                free(old);
                if (!ok) { free(t.p); return save_failed_notice(); }
            }
        }
        p->backed_up = true;
    }
    pump();
    const bool ok = text_write(p->lrc, t.p, t.n, &p->form);
    free(t.p);
    if (!ok) return save_failed_notice();
    p->s.changed = false;
    p->revision++;
    draft_clear();
    media_lyr_key[0] = 0;       // the lyrics page reads it anew
    toast(first ? TX("저장 · 원래 가사는 .bak에", "Saved · the old one is .bak") : TX("저장했어요", "Saved"));
    return true;
}

static void sort_answer(int choice)
{
    if (choice < 0) return;
    if (choice == 0) { sync_sort(&p->s); changed_now(); }
    write_lrc();
}

// True if everything is on the card now.
static bool save(void)
{
    if (!p->s.changed) { toast(TX("바뀐 것이 없어요", "Nothing new")); return true; }
    if (sync_early_count(&p->s))
    {
        static const char *items[2];
        items[0] = TX("시각 순서로 저장", "Sort by time");
        items[1] = TX("이대로 저장", "Save as it is");
        ask(TX("앞줄보다 이른 줄이 있어요", "Some lines begin too early"), items, 2, sort_answer);
        return false;
    }
    return write_lrc();
}

// The draft: the song, the form of its file, then the lines.
static void draft_save(void)
{
    text_t t = {0};
    char head[560];
    const int n = snprintf(head, sizeof(head), "%d %d %d %s\n", p->form.encoding, p->form.crlf, p->backed_up, p->song);
    if (add_text(&t, head, n) && sync_write(&p->s, NULL, add_text, &t)) draft_put(STUDIO_SYNC, "", t.p, t.n);
    free(t.p);
    p->saved_draft = p->revision;
}

static bool draft_load(void)
{
    char name[NOTE_PATH];
    size_t n;
    const char *t = draft_get(name, &n);
    const char *line = t ? memchr(t, '\n', n) : NULL;
    int encoding, crlf, kept, used = 0;
    if (!line || sscanf(t, "%d %d %d %n", &encoding, &crlf, &kept, &used) != 3 || !used || line - t - used >= 512 || line - t <= used) return false;
    char *song = p->song;
    memcpy(song, t + used, line - t - used);
    song[line - t - used] = 0;
    static char path[512];
    snprintf(path, sizeof(path), "%s", song);
    if (!np()->valid || strcmp(np()->path, path))
    {
        // The song it belongs to is not the one that plays: next in the queue, then.
        song_t s = {.path = path, .title = "", .artist = "", .album = ""};
        const int at = player_queue_pos();
        if (file_there(path) && player_add_song(&s, at >= 0)) player_play_queue(at >= 0 ? at + 1 : player_queue_len() - 1);
    }
    song_begin();
    snprintf(p->song, sizeof(p->song), "%s", path);
    beside(".lrc", p->lrc);
    if (sync_read(&p->s, line + 1, n - (line + 1 - t), pump) != SYNC_OK) return false;
    p->form = (text_form_t){(unsigned)encoding <= TEXT_UTF16BE ? encoding : TEXT_UTF8, crlf != 0};
    p->backed_up = kept != 0;
    lines_new();
    p->s.changed = true;
    p->edited = ms();
    p->asked = true;
    return true;
}

// ---------------------------------------------------------------------------
// Timing

static void choose(int line)
{
    if (line >= p->s.count) line = p->s.count - 1;
    if (line < 0) line = 0;
    if (line != p->cur) { p->cur = line; p->revision++; }
}

// The line the key gives a time to: the chosen one, or the one behind it
// if that has its time already.
static int next_line(void)
{
    if (!p->s.count) return -1;
    if (p->s.line[p->cur].ms == SYNC_NONE) return p->cur;
    return p->cur + 1 < p->s.count ? p->cur + 1 : -1;
}

static void stamp_now(bool pen)
{
    // Read first, everything else after: the sound goes on.
    now_playing_t n;
    const uint32_t frame = cpuGetTiming() - p->last_frame;
    player_now(&n);
    const int line = next_line();
    if (!n.valid || !here()) { toast(TX("노래가 나올 때 눌러요", "Press while it plays")); return; }
    if (line < 0) { toast(TX("마지막 줄까지 했어요", "That was the last line")); return; }
    uint32_t at = n.source_ms;
    // The key went down some time in the last frame, on average in its middle.
    if (n.state == PS_PLAYING && frame < BUS_CLOCK / 10)
    {
        // The pen is read by the ARM7 and is here two frames after a key would be.
        const uint32_t ago = frame / (BUS_CLOCK / 1000) / 2 + (pen ? 33 : 0);
        at = at > ago ? at - ago : 0;
    }
    p->run = false;
    sync_set(&p->s, line, (at + 5) / 10 * 10);
    p->cur = line;
    changed_now();
}

static void nudge(int by)
{
    if (!p->s.count) return;
    const uint32_t t = p->s.line[p->cur].ms;
    if (t == SYNC_NONE) { toast(TX("아직 시각이 없는 줄이에요", "This line has no time yet")); return; }
    sync_set(&p->s, p->cur, by < 0 && t < (uint32_t)-by ? 0 : t + by);
    changed_now();
}

static void run(bool on)
{
    if (on && !sync_timed(&p->s)) { toast(TX("시각을 정한 줄이 없어요", "No line has a time yet")); return; }
    p->run = on;
    p->revision++;
    if (!on || !here()) return;
    // From a little before the chosen line.
    const uint32_t t = p->s.line[p->cur].ms;
    if (t != SYNC_NONE) seek_to(t > 2000 ? t - 2000 : 0);
    if (np()->state != PS_PLAYING) player_toggle_pause();
}

// ---------------------------------------------------------------------------
// Drawing

static void clock_text(char *out, size_t size, uint32_t t)
{
    snprintf(out, size, "%lu:%02lu.%lu", (unsigned long)(t / 60000), (unsigned long)(t / 1000 % 60), (unsigned long)(t / 100 % 10));
}

static uint16_t warning(void) { return kit_ink(T->panel) == 0xffff ? RGB(255, 124, 112) : RGB(214, 40, 52); }

static void draw_lines(const sync_t *s, int cur, int mark, bool all)
{
    if (all) panel(TOP, 8, 40, 240, 146);
    int top = cur - 2;
    if (top > s->count - ROWS) top = s->count - ROWS;
    if (top < 0) top = 0;
    for (int i = 0; i < ROWS; i++)
    {
        const int at = top + i, y = 43 + i * ROW;
        char text[160] = "", time[16] = "";
        const bool there = at < s->count, on = there && at == cur;
        bool early = false;
        uint32_t t = SYNC_NONE;
        if (there)
        {
            t = s->line[at].ms;
            early = sync_early(s, at);
            sync_show(s, at, text, sizeof(text));
            if (t == SYNC_NONE) strcpy(time, "--:--");
            else clock_text(time, sizeof(time), t);
        }
        if (!part(10 + i, hs(hs(hi(there, on | (early << 1) | ((at == mark) << 2) | ((t != SYNC_NONE) << 3)), text), time))) continue;
        rect(TOP, 10, y, 236, ROW, T->panel);
        if (!there) continue;
        if (on) rrect(TOP, 12, y + 1, 232, 18, T->accent);
        // The line the next press gives a time to.
        if (at == mark) kit_triangle(TOP, 15, y + 6, 5, 8, 1, on ? T->on_accent : T->accent);
        label(TOP, 25, y + 4, 40, time, on ? T->on_accent : early ? warning() : t == SYNC_NONE ? T->sub : T->text, LEFT);
        label(TOP, 70, y + 4, 170, text, on ? T->on_accent : t == SYNC_NONE ? T->sub : T->text, LEFT);
    }
}

static void draw_strip(uint32_t at, bool all)
{
    static uint32_t shown;
    if (all)
    {
        rect(BOT, 6, 28, 244, 34, blend(T->line, T->text, 90));
        rect(BOT, 7, 29, 242, 32, T->panel);
        shown = UINT32_MAX;
    }
    if (!part(20, hi(hi(at / SLICE, p->revision), here())) && shown != UINT32_MAX) return;
    shown = at / SLICE;
    rect(BOT, STRIP_X, 29, STRIP_W, 32, T->panel);
    const uint16_t past = T->accent, future = blend(T->panel, T->accent, 90);
    const int first = (int)(at / SLICE) - HEAD;
    for (int x = 0; x < STRIP_W; x++)
    {
        const int i = first + x;
        if (i < 0 || i >= p->levels) continue;
        const int v = p->level ? p->level[i] : 0, h = v ? 1 + v * 14 / 255 : 0;
        rect(BOT, STRIP_X + x, 45 - h, 1, h * 2 + 1, x < HEAD ? past : future);
    }
    for (int i = 0; i < p->s.count; i++)
    {
        const uint32_t t = p->s.line[i].ms;
        if (t == SYNC_NONE) continue;
        const int x = (int)(t / SLICE) - first;
        if (x < 0 || x >= STRIP_W) continue;
        const bool on = i == p->cur;
        rect(BOT, STRIP_X + x, 29, 1, 32, T->text);
        if (on) rect(BOT, STRIP_X + (x ? x - 1 : 0), 29, 3, 3, T->text);
    }
    rect(BOT, STRIP_X + HEAD, 29, 2, 32, kit_ink(T->panel) == 0xffff ? RGB(120, 190, 255) : RGB(32, 96, 196));
}

static void draw_edit(bool all)
{
    static char name[48], count[32];
    now_playing_t n = *np();
    const bool song = here();
    if (p->run && song) { const int at = sync_at(&p->s, n.source_ms); choose(at < 0 ? 0 : at); }
    const int next = p->run ? -1 : next_line();
    heading(TX("가사 맞추기", "Time the lyrics"), p->title);
    if (*p->song)
    {
        char at[16];
        clock_text(at, sizeof(at), song ? n.source_ms : 0);
        clip_text(name, sizeof(name) - 12, p->title);
        if (utext_width(name) > 88)
        {
            while (utext_width(name) > 82) { size_t k = strlen(name); do k--; while (k && ((uint8_t)name[k] & 0xc0) == 0x80); name[k] = 0; }
            strcat(name, "..");
        }
        snprintf(name + strlen(name), sizeof(name) - strlen(name), "  %s", at);
        title(name);
    }
    else title(TX("가사 맞추기", "Lyrics"));
    action(p->s.count ? TX("저장", "Save") : "");
    if (all) floor_draw();
    draw_lines(&p->s, p->cur, next, all);
    if (!p->s.count && part(9, hs(4, p->song)))
        label(TOP, 14, 104, 228, *p->song ? TX("이 노래의 가사가 아직 없어요", "No lyrics for this song yet") :
              TX("노래를 틀면 여기서 맞춰요", "Play a song first"), T->sub, CENTER);
    draw_strip(song ? n.source_ms : 0, all);
    if (!p->s.count)
    {
        if (*p->song) btn(B_NOW, 61, 82, 134, 40, true, TX("가사 넣기", "Add lyrics"));
        return;
    }
    btn(B_LESS, 6, 68, 48, 30, false, TX("-0.1초", "-0.1 s"));
    btn(B_MORE, 6, 102, 48, 30, false, TX("+0.1초", "+0.1 s"));
    // The big key. Its words are drawn again whenever the key itself is.
    const bool down = pressed(B_NOW);
    btn(B_NOW, 58, 68, 134, 64, true, "");
    if (part(21, hi(hi(down, focus() == B_NOW), language_en)) || all)
    {
        const uint16_t ink = down ? T->btn_text : T->btn_on_text;
        kit_text(BOT, FONT_16, 62, 81, 126, TX("지금", "Now"), ink, CENTER, false);
        label(BOT, 62, 105, 126, TX("줄이 시작될 때 A", "A as a line begins"), ink, CENTER);
    }
    btn(B_PREV, 196, 68, 54, 20, false, TX("이전 줄", "Prev line"));
    btn(B_NEXT, 196, 90, 54, 20, false, TX("다음 줄", "Next line"));
    btn(B_ERASE, 196, 112, 54, 20, false, TX("지우기", "Clear"));
    btn(B_SEEK, 6, 138, 74, 24, false, TX("5초 전  Y", "Back 5 s  Y"));
    btn(B_PAUSE, 84, 138, 74, 24, false, song && n.state == PS_PLAYING ? TX("멈춤  X", "Pause  X") : TX("재생  X", "Play  X"));
    btn(B_RUN, 162, 138, 88, 24, p->run, TX("미리 듣기", "Preview"));
    snprintf(count, sizeof(count), language_en && p->s.count == 1 ? "%d of %d line" : TX("%d / %d줄", "%d of %d lines"), sync_timed(&p->s), p->s.count);
    if (part(22, hs(1, count))) { fill(BOT, 4, 168, 180, 20, T->panel); label(BOT, 8, 172, 170, count, T->sub, LEFT); }
    btn(B_MENU, 190, 168, 60, 20, false, TX("메뉴", "Menu"));
}

static uint32_t source_key(int i) { return hs(hi(i, p->source[i].read), p->source[i].label); }

static void source_row(int i, int x, int y, int w, bool on)
{
    const source_t *s = p->source + i;
    const uint16_t ink = on ? T->sel_text : T->text;
    const uint16_t c = s->file ? RGB(255, 255, 255) : note_colors[0];
    rect(BOT, x + 1, y, 9, 12, blend(c, 0x8000, 150));
    rect(BOT, x + 2, y + 1, 7, 10, c);
    for (int k = 0; k < 3; k++) rect(BOT, x + 3, y + 3 + k * 2, 5, 1, blend(c, 0x8000, 110));
    const char *kind = s->file ? TX("파일", "File") : TX("메모", "Note");
    const int kw = utext_width(kind);
    label(BOT, x + w - kw - 4, y, kw, kind, on ? ink : T->sub, LEFT);
    label(BOT, x + 17, y, w - kw - 27, s->label, ink, LEFT);
}

static void draw_pick(bool all)
{
    heading(TX("가사로 쓸 글", "Words to use"), p->title);
    title(TX("가져오기", "Bring in"));
    action(p->sources ? TX("쓰기", "Use") : "");
    if (all) floor_draw();
    draw_lines(&p->other, -1, -1, all | p->lines_changed);
    if (p->lines_changed && p->looked >= 0 && !p->other.count) label(TOP, 14, 104, 228, reason(p->why), T->sub, CENTER);
    p->lines_changed = false;
    list_draw(&p->list, all, TX("같은 폴더에 글이 없고 메모도 없어요", "No text files here and no notes"));
}

static void draw_write(bool all)
{
    size_t n;
    const char *t = editor_text(p->ed, &n);
    heading(TX("가사 쓰기", "Write the words"), TX("한 줄에 한 마디씩", "One phrase a line"));
    title(TX("가사 쓰기", "Words"));
    action(TX("완료", "Done"));
    if (all) panel(TOP, 8, 39, 240, 150);
    editor_sheet(p->ed, TOP, 16, 42, 224, 144, SHEET_LINED, all, true);
    int caret = editor_caret(p->ed), from = caret;
    while (from > 0 && t[from - 1] != '\n') from--;
    if (part(0, hi(hi(hi(editor_revision(p->ed), caret), editor_composing(p->ed)), 3)))
        keys_line(t + from, caret - from, editor_composing(p->ed), n ? NULL : TX("첫 줄", "First line"));
    keys_draw(all, TX("줄바꿈", "Enter"));
}

static void draw(bool all)
{
    inside(p->view != EDIT);
    if (p->view == EDIT) draw_edit(all);
    else if (p->view == PICK) draw_pick(all);
    else draw_write(all);
}

// ---------------------------------------------------------------------------
// Words from somewhere

static void sources_free(void)
{
    for (int i = 0; i < p->sources; i++) free(p->source[i].file);
    free(p->source);
    p->source = NULL;
    p->sources = p->list.count = 0;
    sync_free(&p->other);
    p->looked = -1;
}

static void show(int view)
{
    if (view != PICK) sources_free();
    if (view != WRITE) { editor_free(p->ed); p->ed = NULL; }
    p->view = view;
    p->revision++;
    redraw_all();
}

static bool text_name(const char *name)
{
    const char *dot = strrchr(name, '.');
    return dot && *name != '.' && (!strcasecmp(dot, ".txt") || !strcasecmp(dot, ".lrc") || !strcasecmp(dot, ".md"));
}

static void pick_open(void)
{
    show(PICK);
    p->source = calloc(SOURCES, sizeof(*p->source));
    if (!p->source) { complain(SYNC_MEMORY); show(EDIT); return; }
    snprintf(path_a, sizeof(path_a), "%s", p->song);
    char *slash = strrchr(path_a, '/');
    if (slash) slash[1] = 0;
    DIR *d = *path_a ? opendir(path_a) : NULL;
    const struct dirent *e;
    int seen = 0;
    while (d && p->sources < SOURCES && (e = readdir(d)))
    {
        if (!(++seen & 31)) pump();
        if (!text_name(e->d_name)) continue;
        source_t *s = p->source + p->sources;
        s->file = strdup(e->d_name);
        if (!s->file) break;
        s->note = -1;
        s->read = true;
        clip_text(s->label, sizeof(s->label), e->d_name);
        p->sources++;
    }
    if (d) closedir(d);
    for (int i = 0; i < notes_count() && p->sources < SOURCES; i++)
    {
        const note_rec_t *r = notes_at(i);
        if (r->kind != NOTE_TEXT || (r->flags & NOTE_TRASHED)) continue;
        p->source[p->sources++].note = i;
    }
    p->list = (list_t){.y = 27, .rows = SOURCE_ROWS, .count = p->sources, .row = source_row, .key = source_key};
    p->looked = -1;
}

static bool source_path(int i, char out[512])
{
    const source_t *s = p->source + i;
    if (!s->file) { notes_path(notes_at(s->note), out, 512); return true; }
    const char *slash = strrchr(p->song, '/');
    return snprintf(out, 512, "%.*s%s", slash ? (int)(slash + 1 - p->song) : 0, p->song, s->file) < 512;
}

static void look_at(int i)
{
    text_form_t form;
    sync_free(&p->other);
    p->looked = i;
    p->lines_changed = true;
    p->why = SYNC_EMPTY;
    if (source_path(i, path_a)) read_text(path_a, &p->other, &form, &p->why);
}

// The lines take the place of those here. The file keeps its form.
static void take(sync_t *s)
{
    sync_free(&p->s);
    p->s = *s;
    memset(s, 0, sizeof(*s));
    lines_new();
    p->s.changed = true;
    changed_now();
    show(EDIT);
}

static void use_source(void)
{
    if (!p->sources) return;
    if (p->looked != p->list.cursor) look_at(p->list.cursor);
    if (!p->other.count) { complain(p->why); return; }
    take(&p->other);
    words_warn();
}

static void write_open(void)
{
    show(WRITE);
    p->ed = editor_new(TEXT_LIMIT + 8);
    if (!p->ed) { complain(SYNC_MEMORY); show(EDIT); return; }
    editor_wrap(p->ed, 224);
    keys_reset(sp.phone);
    letters_begin();
}

static void write_done(void)
{
    size_t n;
    sync_t s;
    const char *t = editor_text(p->ed, &n);
    const sync_result_t r = sync_read(&s, t, n, pump);
    if (r == SYNC_OK) take(&s);
    else if (r == SYNC_EMPTY) show(EDIT);
    else complain(r);
}

static void get_answer(int choice)
{
    if (choice == 0) write_open();
    else if (choice == 1) pick_open();
}

static void get_words(void)
{
    static const char *items[2];
    if (!*p->song) { toast(TX("노래를 먼저 틀어요", "Play a song first")); return; }
    items[0] = TX("글자판으로 쓰기", "Type them");
    items[1] = TX("메모나 파일에서", "From a note or file");
    ask(p->s.count ? TX("다른 가사 넣기", "Other words") : TX("가사 넣기", "Add lyrics"), items, 2, get_answer);
}

static void line_written(const char *text)
{
    if (text && sync_edit(&p->s, p->cur, text)) changed_now();
}

static void clear_answer(int choice)
{
    if (choice) return;
    sync_clear(&p->s);
    p->cur = 0;
    changed_now();
}

static void shift_answer(int choice)
{
    static const int16_t by[] = {-500, 500, -100, 100};
    if (choice < 0) return;
    sync_shift(&p->s, by[choice]);
    changed_now();
}

static void menu_answer(int choice)
{
    static const char *items[4];
    static char text[256];
    switch (choice)
    {
    case 0: if (here()) { seek_to(0); if (np()->state != PS_PLAYING) player_toggle_pause(); } break;
    case 1: run(!p->run); break;
    case 2:
        sync_show(&p->s, p->cur, text, sizeof(text));
        ask_text(TX("이 줄 고치기", "Edit this line"), text, 250, TX("비워 두면 쉬는 자리", "Empty for a pause"), line_written);
        break;
    case 3:
        items[0] = TX("0.5초 빠르게", "0.5 s earlier"); items[1] = TX("0.5초 늦게", "0.5 s later");
        items[2] = TX("0.1초 빠르게", "0.1 s earlier"); items[3] = TX("0.1초 늦게", "0.1 s later");
        ask(TX("모든 줄 옮기기", "Move all lines"), items, 4, shift_answer);
        break;
    case 4: sync_set(&p->s, p->cur, SYNC_NONE); changed_now(); break;
    case 5:
        items[0] = TX("모두 지우기", "Clear all"); items[1] = TX("그만두기", "Leave them");
        ask(TX("모든 줄의 시각을 지울까요?", "Clear the times of all lines?"), items, 2, clear_answer);
        break;
    case 6: get_words(); break;
    }
}

static void menu(void)
{
    static const char *items[7];
    if (!p->s.count) { get_words(); return; }
    items[0] = TX("처음부터 듣기", "Play from the start");
    items[1] = p->run ? TX("미리 듣기 끝", "End the preview") : TX("미리 듣기", "Preview");
    items[2] = TX("이 줄 고치기", "Edit this line");
    items[3] = TX("모든 줄 옮기기", "Move all lines");
    items[4] = TX("이 줄 시각 지우기", "Clear this time");
    items[5] = TX("시각 모두 지우기", "Clear all times");
    items[6] = TX("다른 가사 넣기", "Other words");
    ask(TX("가사 맞추기", "Lyrics"), items, 7, menu_answer);
}

// ---------------------------------------------------------------------------

static void event(int id)
{
    if (p->view == PICK) { if (id == EV_ACTION) use_source(); return; }
    if (p->view == WRITE) { if (id == EV_ACTION || id == EV_MENU) write_done(); return; }
    switch (id)
    {
    case EV_ACTION: save(); break;
    case EV_MENU: case B_MENU: menu(); break;
    case B_NOW: if (!p->s.count) get_words(); break;    // the time was taken when the stylus came down
    case B_LESS: nudge(-100); break;
    case B_MORE: nudge(100); break;
    case B_PREV: p->run = false; choose(p->cur - 1); break;
    case B_NEXT: p->run = false; choose(p->cur + 1); break;
    case B_ERASE: if (p->s.count) { p->run = false; sync_set(&p->s, p->cur, SYNC_NONE); changed_now(); } break;
    case B_SEEK: player_seek_relative(-5); break;
    case B_PAUSE: player_toggle_pause(); break;
    case B_RUN: run(!p->run); break;
    }
}

static bool write_input(const pad_t *k)
{
    if ((k->tap && k->y < STRIP) || (k->down & KEY_START)) return false;
    if (letters_input(p->ed, k)) return true;
    if (k->rep & (KEY_LEFT | KEY_RIGHT | KEY_UP | KEY_DOWN))
    {
        editor_key(p->ed, k->rep & KEY_LEFT ? KEYS_LEFT : k->rep & KEY_RIGHT ? KEYS_RIGHT : k->rep & KEY_UP ? KEYS_UP : KEYS_DOWN, NULL);
        return true;
    }
    if (k->down & KEY_A) { editor_key(p->ed, KEYS_ENTER, NULL); return true; }
    if (k->down & KEY_X) { if (!editor_paste(p->ed)) toast(TX("붙일 것이 없어요", "Nothing to paste")); return true; }
    pad_t rest = *k;
    const char *text = NULL;
    rest.up &= ~(uint32_t)(KEY_L | KEY_R);
    const int what = keys_input(&rest, &text);
    if (what != KEYS_NONE && !editor_key(p->ed, what, text) && what == KEYS_TEXT) toast(TX("더 쓸 자리가 없어요", "No room for more"));
    return true;
}

static void typed_answer(int choice)
{
    if (choice == 0) write_done();
    else if (choice == 1) show(EDIT);
}

static void step_back(void)
{
    size_t n = 0;
    if (p->view == WRITE) editor_text(p->ed, &n);
    if (!n) { show(EDIT); return; }
    static const char *items[2];
    items[0] = TX("가사로 쓰기", "Use it");
    items[1] = TX("버리기", "Throw away");
    ask(TX("쓴 글이 있어요", "There is text here"), items, 2, typed_answer);
}

static bool input(const pad_t *k)
{
    if (k->tap) p->strip_back = k->y < STRIP && k->x < 55;
    if (p->view != EDIT && (k->down & KEY_B)) { step_back(); return true; }
    if (p->view == WRITE) return write_input(k);
    if (p->view == PICK)
    {
        const int r = list_input(&p->list, k);
        if (r >= 0) use_source();
        return r != -1;
    }
    // The time counts from the moment of the press, so not at the lift.
    if (p->s.count && ((k->down & KEY_A) || (k->tap && k->x >= 58 && k->x < 192 && k->y >= 68 && k->y < 132)))
    {
        stamp_now(k->tap);
        return !k->tap;
    }
    if (k->down & KEY_A) { get_words(); return true; }
    if (k->rep & (KEY_UP | KEY_DOWN)) { p->run = false; choose(p->cur + (k->rep & KEY_UP ? -1 : 1)); return true; }
    if (k->rep & (KEY_LEFT | KEY_RIGHT)) { nudge(k->rep & KEY_LEFT ? -100 : 100); return true; }
    if (k->down & KEY_Y) { player_seek_relative(-5); return true; }
    if (k->down & KEY_X) { player_toggle_pause(); return true; }
    if (k->down & (sp.left ? KEY_R : KEY_L)) { run(!p->run); return true; }
    return false;
}

static void song_answer(int choice)
{
    p->ask_song = false;
    if (choice == 0) { if (write_lrc()) song_load(); }
    else if (choice == 1) { draft_clear(); song_load(); }
    else
    {
        // Wherever it is in the queue.
        song_t s;
        static char path[512];
        const int from = player_queue_pos() < 0 ? 0 : player_queue_pos(), count = player_queue_len();
        for (int i = 0; i < count; i++)
        {
            if (!(i & 63)) pump();
            const int at = (from + i) % count;
            if (!player_queue_song(at, &s, path) || strcmp(path, p->song)) continue;
            player_play_queue(at);
            p->returned = ms();
            p->returning = true;
            return;
        }
        toast(TX("그 노래가 대기열에 없어요", "That song left the queue"));
    }
}

static bool tick(void)
{
    static uint32_t drawn;
    p->last_frame = cpuGetTiming();
    if (!pressed(EV_BACK)) p->strip_back = false;
    if (here() && !p->level && np()->len_ms) { song_begin(); redraw_all(); }    // it has only now been opened
    listen();
    if (p->returning && (here() || ms() - p->returned > 3000)) p->returning = false;
    if (p->view == EDIT && np()->valid && strcmp(np()->path, p->song) && !p->ask_song && !p->returning)
    {
        // Another song plays.
        if (!p->s.changed) { song_load(); return true; }
        static const char *items[3];
        p->ask_song = true;
        items[0] = TX("저장하고 넘어가기", "Save and go on");
        items[1] = TX("버리고 넘어가기", "Go on without");
        items[2] = TX("앞 노래로 돌아가기", "Back to that song");
        ask(TX("노래가 바뀌었어요", "The song has changed"), items, 3, song_answer);
        return true;
    }
    if (p->view == EDIT && !p->asked && player_ready())
    {
        p->asked = true;
        if (p->s.words) { words_warn(); return true; }
    }
    if (p->view == PICK && !p->list.touch && player_ready())
    {
        for (int i = p->list.top; i < p->list.top + SOURCE_ROWS && i < p->sources; i++)
            if (!p->source[i].read)
            {
                p->source[i].read = true;
                note_label(notes_at(p->source[i].note), p->source[i].label, sizeof(p->source[i].label));
                return true;
            }
        if (p->sources && p->looked != p->list.cursor) { look_at(p->list.cursor); return true; }
    }
    if (p->view == EDIT && p->s.changed && p->saved_draft != p->revision && ms() - p->edited > 5000 && player_ready())
    {
        static uint32_t last;
        if (ms() - last > 20000 || !last) { last = ms(); draft_save(); }
    }
    // The strip moves on smoothly while the song plays.
    if (p->view == EDIT && here() && np()->state == PS_PLAYING && ms() - drawn >= 50) { drawn = ms(); return true; }
    return false;
}

static void page_close(void);
static bool page_open(const char *arg)
{
    if (!p && !(p = calloc(1, sizeof(*p)))) return false;
    p->looked = -1;
    p->repeat = player_get_repeat();
    // The song stays until its words are done.
    player_set_repeat(REPEAT_ONE);
    if (arg && !strcmp(arg, "@draft"))
    {
        if (draft_load()) return true;
        toast(TX("쓰던 것을 읽지 못했어요", "Could not read the draft"));
        p->s.changed = false;
        page_close();
        return false;
    }
    song_load();
    return true;
}

static void leave_answer(int choice)
{
    if (choice < 0) return;
    if (choice == 0 && !write_lrc()) return;
    p->s.changed = false;
    draft_clear();
    back();
}

static bool page_leave(void)
{
    if (p->strip_back && p->view != EDIT) { p->strip_back = false; step_back(); return false; }
    if (!p->s.changed) return true;
    static const char *items[2];
    items[0] = TX("저장하고 나가기", "Save and leave");
    items[1] = TX("저장하지 않기", "Leave without");
    ask(TX("맞춘 가사를 저장할까요?", "Save the lyrics?"), items, 2, leave_answer);
    return false;
}

static void page_close(void)
{
    if (!p) return;
    // Closed in spite of a question: what was done is not lost.
    if (p->s.changed) write_lrc();
    player_set_repeat(p->repeat);
    sources_free();
    editor_free(p->ed);
    sync_free(&p->s);
    free(p->level);
    free(p);
    p = NULL;
    floor_free();
}

const page_t page_sync = {.ko = "가사 맞추기", .en = "Lyrics", .open = page_open, .leave = page_leave, .close = page_close, .draw = draw,
                          .event = event, .input = input, .tick = tick};
