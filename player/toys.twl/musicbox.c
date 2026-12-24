// A movement of 18 notes with a hand crank, on a small wooden box. The hand
// turns the crank, a worm turns the cylinder, its pins pluck the comb: the
// speed of the hand is the speed of the tune. A key at the back winds a
// spring that plays on its own and tires at the end. The cylinder unrolls
// into a board where pins are set and pulled out; tunes are text files in
// Drawer/Musicbox (phys_musicbox.h).
//
// The board is flat and drawn by the 3D circuit as well: an eye straight in
// front of it at a distance where one dot of the screen is 64 vtxi() units.
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <strings.h>
#include <sys/stat.h>
#include "toy.h"
#include "phys_musicbox.h"
#include "gen/musicbox.h"
#include "../arm9/source/session.h"
#include "../arm9/source/storage.h"

enum { TITLE_W = 128, TITLE_H = 32, WORDS_W = 256, WORDS_H = 16, FILES = 48, FILE_ROOM = 56, OWN = 255, PINS = 190 };
#define LID_WIDE 94.f
#define KEY_SECONDS 5.3f                // of music for one radian of the key
#define TURN 6.2831853f

static struct { uint8_t used, lid, tune, spring; float at; char file[FILE_ROOM]; } keep;

static struct {
    mb_tune_t t;
    uint16_t title[TITLE_W * TITLE_H], words[WORDS_W * WORDS_H];
    char file[FILES][FILE_ROOM];        // the user's tunes, by name
    int files;
    int16_t cs[MB_STEPS][2];            // where the pins of a step stand on the cylinder, 1/4096
    char name[MB_NAME], by[MB_NAME];    // in the language of the screen
} *g;

static body_t b;
static mb_move_t m;
static float ring[MB_NOTES], lift[MB_NOTES];
static int8_t of_tooth[MB_NOTES], of_channel[16];       // which channel sounds a tooth, which tooth a channel sounds
static uint8_t take_of[S_GROUPS];
static int few;                                         // small sounds that may still start in this step: each costs a tenth of a millisecond

enum { H_NONE, H_BODY, H_CRANK, H_COMB, H_LID, H_KEY, H_BOARD };
static int hand;
static float angle, want, key_turn, key_want;           // the stylus on the crank or the key, and what they still have to follow
static int tooth, px0, py0, held_for;
static bool still;                                      // the stylus has not moved yet: a tap
static int resting;                                     // steps since the hand let go of the box, -1: it stands

static struct { float a, w; bool open, held; float hand; } lid;
static float closer, closer_to;                         // 0 the whole box, 1 the comb
static enum { AUTO_NO, AUTO_TURN, AUTO_WIND, AUTO_BACK } self;  // the START line winds the spring
static int self_for;

static enum { MOTOR_NO, MOTOR_TAP, MOTOR_HOLD } motor;  // the A button turns the crank
static float quick, slow, tapped;                       // steps to go: up to the next note, and after it; steps a second
static int since_tap, a_held, y_held;
static float pace;                                      // steps a second, smoothed for the sheet

static bool board;                                      // the unrolled cylinder is on the screen
static float slide, scroll, scroll_to, scroll0;         // slide 0..1: it comes in from the right; scroll in dots
static int col, line_, button, moved_way, cur_col, cur_row, repeat;
static bool play, cursor, changed_;
static bool words_new, title_new, words_send, title_send, names_en;
static int words_key;
enum { ASK_NO, ASK_TUNES, ASK_CLEAR };
static int asks;
static bool save_soon;

// Without the card (toy_card()) nothing is read or written. The last tune on the cylinder outlives the box being put
// down: with its changes until they are written, and as it was while its file cannot be read.
static struct { mb_tune_t t; char file[FILE_ROOM]; uint8_t tune; bool there, changed; } spare;
static char absent[FILE_ROOM];                          // the file that is remembered while a tune of the box stands in for it
static bool drop;                                       // the user gives the changes up

static mt toy_mt(void)
{
    return body_mt(&b, 0, -1.7f, 0);
}
static bool from_back(void) { return b.r.m[8] < 0; }
static rot_t view_front(void) { return rot_rest(43, -13); }
static rot_t view_back(void) { return rot_rest(20, 152); }
static float nominal(void) { return g->t.tempo * (1 / 60.f); }

// ---------------------------------------------------------------------------
// Sound. Every tone stops when its tooth is touched, so each channel is
// known by its tooth; whatever else takes a channel ends that.

static int start(int group, int take, float loud, float pitch, float pan)
{
    const int c = snd_take(group, take, loud, pitch, pan);
    if (c < 0) return c;
    const int t = of_channel[c & 15];
    if (t >= 0) { of_tooth[t] = -1; of_channel[c & 15] = -1; }
    return c;
}

static void noise(int group, float loud, float pitch, float pan)
{
    if (loud < .02f) return;
    take_of[group] += 1 + (toy_random() > .6f);
    start(group, take_of[group], loud, pitch * (.97f + toy_random() * .06f), pan);
}

static void forget_channels(void)
{
    memset(of_tooth, -1, sizeof(of_tooth));
    memset(of_channel, -1, sizeof(of_channel));
}

static bool shut(void) { return lid.a < 6 && !board; }   // duller: the lid keeps the high part in
static float side(int t) { return (t - 8.5f) * .055f * (from_back() ? -1 : 1); }

static void damp(int t)                 // something touches a tooth that still swings
{
    if (ring[t] < .03f) return;
    if (of_tooth[t] >= 0) { of_channel[of_tooth[t]] = -1; snd_stop(of_tooth[t]); of_tooth[t] = -1; }
    if (few > 0) { few--; noise(S_BUZZ, clampf(.12f + ring[t] * .8f, 0, .8f) * (shut() ? .5f : 1), .8f + t * .025f, side(t)); }
    ring[t] = 0;
}

static void pluck(int t, float hard)
{
    const float loud = clampf(.55f + hard * .5f, 0, 1);
    damp(t);
    const int c = start(S_RING, t, loud * (shut() ? .55f : .9f), 1, side(t));
    if (c >= 0) { of_tooth[t] = c; of_channel[c & 15] = t; }
    if (few > 0) { few--; start(S_PLUCK, t, loud * (shut() ? .16f : .7f), 1, side(t)); }
    ring[t] = .6f + hard * .4f;
}

static void pluck_all(uint32_t pins, float hard)
{
    // Many at once share the room, or they would clip. From the highest down, as many as there are channels.
    const int n = __builtin_popcount(pins);
    const float k = n > 3 ? hard * .4f : hard;
    for (int t = MB_NOTES - 1, left = 9; t >= 0; t--)
    {
        if (!(pins >> t & 1)) continue;
        if (left-- > 0) pluck(t, k);
        else ring[t] = .6f;
    }
}

// ---------------------------------------------------------------------------
// Tunes

static void name_words(void)
{
    mb_word(g->name, sizeof(g->name), *g->t.title ? g->t.title : TX("이름 없는 곡", "Without a name"), language_en);
    mb_word(g->by, sizeof(g->by), g->t.by, language_en);
    names_en = language_en;
    title_new = true;
    toy_top();
}

static void tune_ready(void)            // another tune is on the cylinder, or it has another length
{
    const int n = g->t.steps;
    for (int i = 0; i < n; i++)
    {
        const int a = 2549 - i * 32768 / n;             // the comb stands 28 degrees above the front of the cylinder
        g->cs[i][0] = cosLerp(a);
        g->cs[i][1] = sinLerp(a);
    }
    if (!(m.at >= 0 && m.at < n)) m.at = 0;
    scroll = scroll_to = clampf(scroll_to, 0, n > 20 ? n * 11 - 220 : 0);
    if (cur_col >= n) cur_col = n - 1;
    name_words();
}

static void folder(char *out, size_t size, const char *file)
{
    char s[FILE_ROOM + 16];
    snprintf(s, sizeof(s), "Musicbox/%s", file);
    full_path(s, out, size);
}

static bool save_tune(void)             // false: the card refuses, or is away; the changes stay
{
    static char base[132], path[160];
    if (!g || !changed_) return true;
    if (!toy_card()) return false;
    save_soon = false;
    // Until it is written the box remembers what it did before: never a file that does not exist.
    const uint8_t tune_was = keep.tune;
    char file_was[FILE_ROOM];
    memcpy(file_was, keep.file, sizeof(file_was));
    bool ok = true;
    if (!*keep.file || keep.tune != OWN)
    {
        // The name of the tune, or the next free number behind it.
        mb_word(g->name, sizeof(g->name), g->t.title, language_en);
        if (!session_name(g->name, base, sizeof(base))) snprintf(base, sizeof(base), "%s", TX("곡", "Tune"));
        char *dot = strrchr(base, '.');
        if (dot && !strcasecmp(dot, ".m3u8")) *dot = 0;
        clip_text(path, FILE_ROOM - 9, base);
        snprintf(base, sizeof(base), "%.60s", path);
        for (int n = 1; ; n++)
        {
            if (n == 100) { ok = false; errno = EEXIST; break; }
            if (n == 1) snprintf(keep.file, sizeof(keep.file), "%.46s.txt", base);
            else snprintf(keep.file, sizeof(keep.file), "%.46s %d.txt", base, n);
            folder(path, sizeof(path), keep.file);
            if (!file_there(path)) break;
        }
        keep.tune = OWN;
    }
    char *text = ok ? big_alloc(MB_TEXT) : NULL;
    if (text)
    {
        const size_t n = mb_write(&g->t, text, MB_TEXT);
        full_path("", path, sizeof(path));
        path[strlen(path) - 1] = 0;
        mkdir(path, 0777);
        folder(path, sizeof(path), "");
        path[strlen(path) - 1] = 0;
        mkdir(path, 0777);
        pump();
        folder(path, sizeof(path), keep.file);
        ok = n && store_replace(path, text, n);
        free(text);
        if (!ok) save_failed_notice();
    }
    else if (ok) { ok = false; toast(TX("메모리가 모자라요", "Not enough memory")); }
    else save_failed_notice();
    if (ok) changed_ = false;
    else
    {
        keep.tune = tune_was;
        memcpy(keep.file, file_was, sizeof(keep.file));
    }
    words_new = true;
    toy_changed();
    toy_top();
    return ok;
}

static bool load_built_in(int i)
{
    if (i < 0 || i >= MUSICBOX_TUNES) i = 0;
    const uint32_t from = MUSICBOX_TUNE_AT + musicbox_tune[i], to = MUSICBOX_TUNE_AT + musicbox_tune[i + 1];
    if (to > pack.data_size || from >= to || !mb_read(&g->t, (const char *)pack.data + from, to - from)) { mb_clear(&g->t, 64); }
    keep.tune = i;
    keep.file[0] = 0;
    return true;
}

static bool load_file(const char *file)
{
    static char path[160];
    size_t n = 0;
    if (!toy_card()) return false;
    folder(path, sizeof(path), file);
    store_recover(path);
    pump();
    char *s = store_read_file(path, 65536, &n);
    mb_tune_t *t = s ? big_alloc(sizeof(*t)) : NULL;
    const bool ok = t && mb_read(t, s, n);
    free(s);
    if (ok)
    {
        if (!*t->title) snprintf(t->title, sizeof(t->title), "%.*s", (int)(strlen(file) - 4), file);
        g->t = *t;
        keep.tune = OWN;
        if (file != keep.file) snprintf(keep.file, sizeof(keep.file), "%s", file);
    }
    free(t);
    return ok;
}

static void stop_all(void)
{
    m.runs = play = false;
    motor = MOTOR_NO;
    self = AUTO_NO;
    want = 0;
}

static void fetch_absent(void)          // the card is back
{
    char file[FILE_ROOM];
    memcpy(file, absent, sizeof(file));
    *absent = 0;
    if (!load_file(file)) return;
    m.at = isfinite(keep.at) ? clampf(keep.at, 0, g->t.steps - .01f) : 0;
    tune_ready();
    toy_changed();
}

static int put_next;
static void put_tune(int i, bool any);

static void put_anyway(int i)           // the answer: the changes are given up
{
    if (!g || i != 0) return;
    drop = true;
    put_tune(put_next, true);
}

static void ask_drop(void (*answer)(int))
{
    static const char *line[1];
    line[0] = TX("버리기", "Discard");
    ask(TX("저장 안 된 곡을 버릴까요?", "Discard the unsaved tune?"), line, 1, answer);
}

// i: 0..MUSICBOX_TUNES - 1, then the files. any: a file that is no tune is passed over, for the next one.
static void put_tune(int i, bool any)
{
    if (!toy_card() && ((changed_ && !drop) || i >= MUSICBOX_TUNES)) { drop = false; toy_no_card(); return; }
    const bool given_up = drop && changed_;
    if (drop) changed_ = false;
    drop = false;
    if (!save_tune())                   // the card refuses: without a way out this tune would stay for ever
    {
        put_next = i;
        ask_drop(put_anyway);
        return;
    }
    // A file only takes this one's place when it could be read.
    while (i >= MUSICBOX_TUNES && i - MUSICBOX_TUNES < g->files && !load_file(g->file[i - MUSICBOX_TUNES]))
    {
        if (!any) { changed_ |= given_up; toast(TX("읽을 수 없는 곡이에요", "This tune cannot be read")); return; }
        i = (i + 1) % (MUSICBOX_TUNES + g->files);
    }
    const bool ran = m.runs;
    stop_all();
    if (i < MUSICBOX_TUNES || i - MUSICBOX_TUNES >= g->files) load_built_in(i);
    changed_ = save_soon = false;
    *absent = 0;
    m.at = g->t.steps - .5f;
    cur_col = 0;
    scroll_to = 0;
    m.runs = ran && m.spring > 1;
    tune_ready();
    toy_changed();
    noise(S_CLACK, .5f, .8f, 0);
}

static void list_files(void)
{
    static char path[160];
    g->files = 0;
    if (!toy_card()) return;
    folder(path, sizeof(path), "");
    path[strlen(path) - 1] = 0;
    DIR *d = opendir(path);
    if (!d) return;
    struct dirent *e;
    for (int seen = 0; seen < 2000 && (e = readdir(d)); seen++)
    {
        if (!(seen & 7)) pump();
        const size_t n = strlen(e->d_name);
        if (e->d_type == DT_DIR || e->d_name[0] == '.' || n < 5 || n >= FILE_ROOM || strcasecmp(e->d_name + n - 4, ".txt")) continue;
        int at = 0;
        while (at < g->files && strcasecmp(g->file[at], e->d_name) < 0) at++;
        if (at >= FILES) continue;
        if (g->files < FILES) g->files++;
        memmove(g->file[at + 1], g->file[at], (size_t)(g->files - 1 - at) * FILE_ROOM);
        memcpy(g->file[at], e->d_name, n + 1);
    }
    closedir(d);
}

static int tune_now(void)               // its place in the list
{
    if (keep.tune != OWN) return keep.tune;
    for (int i = 0; i < g->files; i++) if (!strcasecmp(g->file[i], keep.file)) return MUSICBOX_TUNES + i;
    return 0;
}

static void next_tune(void)
{
    list_files();
    put_tune((tune_now() + 1) % (MUSICBOX_TUNES + g->files), true);
}

static void edited(void)
{
    if (!changed_) words_new = true;
    changed_ = true;
    drop = false;
    *absent = 0;                        // from now on this one counts
    toy_top();
}

// ---- The questions

enum { Q_NEXT, Q_CHOOSE, Q_NEW, Q_NAME, Q_DELETE, Q_LONG, Q_TEMPO };
static const int16_t longs[8] = {32, 48, 64, 80, 96, 112, 128, 144}, tempos[8] = {90, 120, 150, 180, 210, 240, 300, 360};
static char item[8][44];
static const char *items[8];
static uint8_t what_is[8];
static int page_;
static void ask_page(void);

static void picked(int i)
{
    if (!g || i < 0) return;
    const int all = MUSICBOX_TUNES + g->files, from = page_ * 7;
    if (i < 7 && from + i < all) put_tune(from + i, false);
    else { page_ = (page_ + 1) * 7 >= all ? 0 : page_ + 1; ask_page(); }
}

static void ask_page(void)
{
    const int all = MUSICBOX_TUNES + g->files;
    int n = 0;
    for (int i = page_ * 7; n < 7 && i < all; i++, n++)
    {
        if (i < MUSICBOX_TUNES)
        {
            // Only the title of it: the first lines of its text.
            const char *s = (const char *)pack.data + MUSICBOX_TUNE_AT + musicbox_tune[i], *e = memchr(s, '\n', musicbox_tune[i + 1] - musicbox_tune[i]);
            char both[MB_NAME] = "";
            if (e && e - s > 7 && e - s < MB_NAME + 6) snprintf(both, sizeof(both), "%.*s", (int)(e - s) - 7, s + 7);
            mb_word(item[n], sizeof(item[n]), both, language_en);
        }
        else
        {
            char bare[FILE_ROOM];
            snprintf(bare, sizeof(bare), "%.*s", (int)strlen(g->file[i - MUSICBOX_TUNES]) - 4, g->file[i - MUSICBOX_TUNES]);
            clip_text(item[n], sizeof(item[n]), bare);
        }
        items[n] = item[n];
    }
    if (all > 7)
    {
        snprintf(item[n], sizeof(item[n]), TX("다음 쪽 (%d/%d)", "More (%d/%d)"), page_ + 1, (all + 6) / 7);
        items[n] = item[n];
        n++;
    }
    ask(TX("곡 고르기", "Choose a tune"), items, n, picked);
}

static void new_named(const char *text)
{
    if (!g || !text) return;
    if (drop) changed_ = false;
    drop = false;
    if (!save_tune()) { if (!toy_card()) toy_no_card(); return; }
    stop_all();
    mb_clear(&g->t, 64);
    snprintf(g->t.title, sizeof(g->t.title), "%s", *text ? text : TX("새 곡", "New tune"));
    for (char *c = g->t.title; *c; c++) if (*c == '|') *c = '/';
    keep.tune = OWN;
    keep.file[0] = 0;
    m.at = 63.5f;
    cur_col = 0;
    scroll_to = 0;
    edited();
    if (!board) { board = true; slide = 0; }
    save_tune();
    save_soon = changed_ && !toy_card();
    tune_ready();
}

static void renamed(const char *text)
{
    static char old[160];
    if (!g || !text || !*text || !strcmp(text, g->name)) return;
    if (!toy_card()) { toy_no_card(); return; }
    const bool had = *keep.file, was = changed_;            // no file yet, if it was made without the card
    char file_was[FILE_ROOM], title_was[MB_NAME];
    memcpy(file_was, keep.file, sizeof(file_was));
    memcpy(title_was, g->t.title, sizeof(title_was));
    folder(old, sizeof(old), keep.file);
    snprintf(g->t.title, sizeof(g->t.title), "%s", text);
    for (char *c = g->t.title; *c; c++) if (*c == '|') *c = '/';
    keep.file[0] = 0;                   // a new file; the old one goes only when that is written
    changed_ = true;
    if (!save_tune())                   // it keeps its name, or the next writing would leave two files
    {
        memcpy(keep.file, file_was, sizeof(keep.file));
        memcpy(g->t.title, title_was, sizeof(title_was));
        changed_ = was;
    }
    else if (had) remove(old);
    name_words();
}

static void deleted(int i)
{
    static char path[160];
    if (!g || i != 0 || keep.tune != OWN) return;
    if (!toy_card()) { toy_no_card(); return; }
    folder(path, sizeof(path), keep.file);
    if (*keep.file && remove(path)) { save_failed_notice(); return; }
    changed_ = false;
    put_tune(0, false);
}

static void lengthened(int i)
{
    if (!g || i < 0 || i > 7 || longs[i] == g->t.steps) return;
    stop_all();
    g->t.steps = longs[i];
    edited();
    tune_ready();
}

static void paced(int i)
{
    if (!g || i < 0 || i > 7) return;
    g->t.tempo = tempos[i];
    edited();
}

static void cleared(int i)
{
    if (!g || i != 0) return;
    memset(g->t.pin, 0, sizeof(g->t.pin));
    edited();
}

static void do_it(int what)
{
    static char title_[40];
    switch (what)
    {
    case Q_NEXT: next_tune(); break;
    case Q_CHOOSE: page_ = tune_now() / 7; ask_page(); break;
    case Q_NEW: ask_text(TX("새 곡", "New tune"), "", 45, TX("곡 이름", "Its name"), new_named); break;
    case Q_NAME: ask_text(TX("이름 바꾸기", "Rename"), g->name, 45, TX("곡 이름", "Its name"), renamed); break;
    case Q_DELETE:
        items[0] = TX("지우기", "Delete");
        ask(TX("이 곡 파일을 지울까요?", "Delete this file?"), items, 1, deleted);
        break;
    case Q_LONG:
        for (int k = 0; k < 8; k++) { snprintf(item[k], sizeof(item[k]), TX("%d칸", "%d steps"), longs[k]); items[k] = item[k]; }
        snprintf(title_, sizeof(title_), TX("길이: 지금 %d칸", "Length: %d steps now"), g->t.steps);
        ask(title_, items, 8, lengthened);
        break;
    case Q_TEMPO:
        for (int k = 0; k < 8; k++) { snprintf(item[k], sizeof(item[k]), TX("1분에 %d박", "%d beats a minute"), tempos[k] / g->t.beat); items[k] = item[k]; }
        snprintf(title_, sizeof(title_), TX("빠르기: 지금 %d박", "Tempo: %d beats now"), g->t.tempo / g->t.beat);
        ask(title_, items, 8, paced);
        break;
    }
}

static int after;
static void dropped(int i)
{
    if (!g || i != 0) return;
    drop = true;
    do_it(after);
}

static void answered(int i)
{
    if (!g || i < 0 || i > 7) return;
    after = what_is[i];
    if (!toy_card())
    {
        if (after == Q_NAME || after == Q_DELETE) { toy_no_card(); return; }
    }
    if (changed_ && after <= Q_NEW && !save_tune()) { ask_drop(dropped); return; }      // another tune would push this one off the cylinder
    do_it(after);
}

static void add(int *n, int what, const char *text)
{
    what_is[*n] = what;
    snprintf(item[*n], sizeof(item[*n]), "%s", text);
    items[*n] = item[*n];
    ++*n;
}

static void ask_tunes(void)
{
    char s[44];
    int n = 0;
    drop = false;
    list_files();
    add(&n, Q_NEXT, TX("다음 곡", "Next tune"));
    add(&n, Q_CHOOSE, TX("곡 고르기", "Choose a tune"));
    add(&n, Q_NEW, TX("새로 만들기", "New tune"));
    if (keep.tune == OWN) { add(&n, Q_NAME, TX("이름 바꾸기", "Rename")); add(&n, Q_DELETE, TX("지우기", "Delete")); }
    if (board)
    {
        snprintf(s, sizeof(s), TX("길이: %d칸", "Length: %d steps"), g->t.steps);
        add(&n, Q_LONG, s);
        snprintf(s, sizeof(s), TX("빠르기: 1분에 %d박", "Tempo: %d beats"), g->t.tempo / g->t.beat);
        add(&n, Q_TEMPO, s);
    }
    ask(TX("오르골 곡", "Tunes"), items, n, answered);
}

// ---------------------------------------------------------------------------
// Opening and putting down

static void enter(void)
{
    body_set(&b, rot_id());
    b.home = view_front();
    b.r = b.home;
    keep.file[FILE_ROOM - 1] = 0;
    if (strpbrk(keep.file, "/\\:")) keep.file[0] = 0;        // a name, never a way to somewhere else
    if (!keep.used) { memset(&keep, 0, sizeof(keep)); keep.used = 1; keep.lid = 1; keep.spring = 0; }
    g = big_alloc(sizeof(*g));
    memset(&m, 0, sizeof(m));
    memset(ring, 0, sizeof(ring));
    memset(lift, 0, sizeof(lift));
    forget_channels();
    hand = H_NONE;
    resting = -1;
    self = AUTO_NO;
    motor = MOTOR_NO;
    board = play = cursor = changed_ = save_soon = words_send = title_send = false;
    asks = ASK_NO;
    want = key_want = closer = closer_to = slide = scroll = scroll_to = pace = 0;
    cur_col = 0;
    cur_row = 7;
    button = col = line_ = -1;
    words_key = -1;
    lid.open = keep.lid;
    lid.held = false;
    lid.w = 0;
    lid.a = lid.open ? LID_WIDE : 0;
    if (!g) { toast(TX("메모리가 모자라요", "Not enough memory")); return; }
    memset(g, 0, sizeof(*g));
    *absent = 0;
    drop = false;
    const bool own = keep.tune == OWN && strlen(keep.file) > 4, away = own && !toy_card();
    if (spare.there && (spare.changed || (away && !strcmp(spare.file, keep.file))))
    {
        g->t = spare.t;
        keep.tune = spare.tune;
        memcpy(keep.file, spare.file, sizeof(keep.file));
        changed_ = save_soon = spare.changed;
    }
    else if (away)
    {
        memcpy(absent, keep.file, sizeof(absent));
        load_built_in(0);
    }
    else if (!own || !load_file(keep.file)) load_built_in(keep.tune == OWN ? 0 : keep.tune);
    spare.there = false;
    m.at = !*absent && isfinite(keep.at) ? clampf(keep.at, 0, g->t.steps - .01f) : 0;
    m.spring = clampf(keep.spring, 0, MB_WOUND);
    key_turn = m.spring / KEY_SECONDS;
    tune_ready();
    noise(S_KNOCK, .6f, .9f, 0);
}

static void leave(void)
{
    if (!g) return;
    save_tune();
    if (*absent)
    {
        keep.tune = OWN;
        memcpy(keep.file, absent, sizeof(keep.file));
    }
    else
    {
        spare.t = g->t;
        spare.tune = keep.tune;
        memcpy(spare.file, keep.file, sizeof(spare.file));
        spare.changed = changed_;
        spare.there = true;
        keep.at = m.at;
    }
    keep.lid = lid.open;
    keep.spring = (uint8_t)clampf(m.spring, 0, 250);
    toy_changed();
    free(g);
    g = NULL;
}

// ---------------------------------------------------------------------------
// The board: 18 rows of 7 dots, a step is 11 dots wide

enum { BX = 30, BY = 36, CELL = 11, ROW = 7, WIDE = 220, HIGH_ = 126, BAR_Y = 164, BTN_Y = 171, BTN_H = 18 };
enum { B_PLAY, B_TUNES, B_CLEAR, B_SAVE, B_CLOSE, BUTTONS };

static float scroll_most(void) { return clampf(g->t.steps * CELL - WIDE, 0, 9999); }

static void board_open(bool on)
{
    if (on == board) return;
    board = on;
    stop_all();
    if (on)
    {
        slide = 0;
        cur_col = (int)(m.at + .9f) % g->t.steps;
        scroll = scroll_to = clampf(((int)(m.at + .9f) % g->t.steps - 4) * CELL, 0, scroll_most());
        noise(S_CLACK, .7f, .7f, 0);
        words_new = true;
    }
    else
    {
        if (changed_) save_soon = true;
        noise(S_GEAR, 1, .8f, 0);
    }
    b.homing = true;
    b.home = view_front();
    toy_read();
    toy_top();
}

static void play_from(int step_)
{
    play = true;
    m.runs = false;
    m.crank_w = nominal() / mb_ratio(&g->t);
    m.lash = MB_PLAY;
    m.at = step_ ? step_ - .5f : g->t.steps - .5f;
    words_new = true;
    toy_top();
}

static void board_do(int i)
{
    noise(S_CLACK, .5f, 1.1f, 0);
    if (i == B_PLAY) { if (play) { play = false; words_new = true; toy_top(); } else play_from(cursor ? cur_col : (int)(scroll / CELL + .9f)); }
    else if (i == B_TUNES) asks = ASK_TUNES;
    else if (i == B_CLEAR) asks = ASK_CLEAR;
    else if (i == B_SAVE)
    {
        if (!changed_) toast(TX("이미 저장했어요", "Already saved"));
        else if (!toy_card()) toy_no_card();
        save_soon = changed_;           // without the card: as soon as it is back
    }
    else board_open(false);
}

static bool cell_at(int x, int y, int *c, int *r)
{
    *r = MB_NOTES - 1 - (int)clampf((y - BY) / ROW, 0, MB_NOTES - 1);
    *c = (int)((x - BX + scroll) / CELL);
    return *c >= 0 && *c < g->t.steps;
}

static void toggle(int c, int r)
{
    if (c < 0 || c >= g->t.steps) return;
    g->t.pin[c] ^= 1u << r;
    if (!(g->t.pin[c] >> r & 1)) noise(S_CLACK, .6f, 1.2f, side(r));
    edited();
}

static void board_pen(int what, int x, int y)
{
    int c, r;
    if (what == PEN_ON)
    {
        hand = H_BOARD;
        px0 = x; py0 = y;
        button = -1;
        line_ = col = -1;
        moved_way = 0;                  // 1 up and down along the notes, 2 sideways: scrolling, 3 the strip below
        scroll0 = scroll;
        cursor = false;
        if (y >= BTN_Y - 2) { button = clampf((x - 4) / 50, 0, BUTTONS - 1); return; }
        if (y >= BY + HIGH_) moved_way = 3;
        else if (y < BY - 1) moved_way = 2;
        else if (cell_at(x, y, &c, &r) || x < BX)
        {
            line_ = r;
            col = x < BX ? -1 : c;
            if (!(col >= 0 && g->t.pin[col] >> r & 1)) pluck(r, .5f);
            toy_top();
        }
    }
    if (what == PEN_GO && hand == H_BOARD)
    {
        if (moved_way == 0 && col >= 0 && abs(x - px0) > 8) { moved_way = 2; line_ = col = -1; toy_top(); }
        if (moved_way == 2) scroll = scroll_to = clampf(scroll0 - (x - px0), 0, scroll_most());
        if (moved_way < 2 && line_ >= 0)
        {
            cell_at(px0, y, &c, &r);
            if (r != line_) { line_ = r; pluck(r, .4f); toy_top(); }
        }
    }
    if (moved_way == 3 && what != PEN_OFF) scroll_to = clampf((x - BX) * (g->t.steps * CELL / (float)WIDE) - WIDE / 2, 0, scroll_most());
    if (what == PEN_OFF)
    {
        if (button >= 0 && y >= BTN_Y - 8 && (int)clampf((x - 4) / 50, 0, BUTTONS - 1) == button) board_do(button);
        else if (moved_way < 2 && col >= 0 && line_ >= 0) { toggle(col, line_); cur_col = col; cur_row = line_; }
        button = -1;
        hand = H_NONE;
        col = line_ = -1;
        toy_top();
    }
}

static void board_keys(unsigned down, unsigned held)
{
    const unsigned cross = held & (KEY_LEFT | KEY_RIGHT | KEY_UP | KEY_DOWN);
    repeat = cross ? repeat + 1 : 0;
    const unsigned go = down | (repeat > 16 && repeat % 3 == 0 ? cross : 0);
    if (go & cross)
    {
        const int was = cur_row, n = g->t.steps;
        if (!cursor && !play) cur_col = (int)clampf(cur_col, ceilf(scroll / CELL), (scroll + WIDE) / CELL - 1);
        else if (go & KEY_LEFT) cur_col = cur_col ? cur_col - 1 : down & KEY_LEFT ? n - 1 : 0;
        else if (go & KEY_RIGHT) cur_col = cur_col < n - 1 ? cur_col + 1 : down & KEY_RIGHT ? 0 : n - 1;
        if (cursor && go & KEY_UP && cur_row < MB_NOTES - 1) cur_row++;
        if (cursor && go & KEY_DOWN && cur_row) cur_row--;
        if (cur_row != was) pluck(cur_row, .3f);
        cursor = true;
        scroll_to = clampf(scroll_to, cur_col * CELL - WIDE + 3 * CELL, cur_col * CELL - 2 * CELL);
        scroll_to = clampf(scroll_to, 0, scroll_most());
        toy_top();
    }
    if (down & KEY_A)
    {
        cursor = true;
        toggle(cur_col, cur_row);
        if (g->t.pin[cur_col] >> cur_row & 1) pluck(cur_row, .6f);
    }
    if (down & KEY_Y) board_do(B_PLAY);
    if (down & KEY_X) board_open(false);
}

// ---------------------------------------------------------------------------
// The hands

static bool turn_at(int x, int y, float cx, float cy, float z, float *a, float *r)
{
    const mt q = toy_mt();
    float lx, ly;
    if (!gx_pick(&q, x, y, z, &lx, &ly)) return false;
    lx -= cx; ly -= cy;
    *r = sqrtf(lx * lx + ly * ly);
    *a = atan2f(ly, lx);
    return true;
}

static bool comb_at(int x, int y, float *cx, float *cz)         // on the height of the comb
{
    if (b.r.m[7] < .12f || lid.a < 40) return false;
    const mt q = toy_mt(), down = mt_turn(0, -90), k = mt_mul(&q, &down);
    float ly;
    if (!gx_pick(&k, x, y, MUSICBOX_CY, cx, &ly)) return false;
    *cz = -ly;
    return true;
}

static int tooth_at(int x, int y)
{
    float cx, cz;
    if (!comb_at(x, y, &cx, &cz) || cz < MUSICBOX_TIP - .25f || cz > MUSICBOX_SLIT0 + .35f) return -1;
    const float t = (cx - MUSICBOX_X0) / MUSICBOX_PITCH;
    return t >= -1.2f && t < MB_NOTES + 1.2f ? (int)clampf(t, 0, MB_NOTES - 1) : -1;
}

static bool on_cylinder(int x, int y)
{
    float cx, cz;
    return comb_at(x, y, &cx, &cz) && cz < MUSICBOX_TIP - .1f && cz > MUSICBOX_AZ - 1.1f && cx > -3.4f && cx < 3;
}

static mt lid_mt(const mt *q)
{
    const mt hinge = mt_move(0, MUSICBOX_H / 2, -MUSICBOX_D / 2), t = mt_turn(0, -lid.a), h = mt_mul(&hinge, &t);
    return mt_mul(q, &h);
}

static bool on_lid(int x, int y, float *along)          // along: 0 at the hinge, 1 at its lip
{
    const mt q = toy_mt(), l = lid_mt(&q), flat = mt_turn(0, -90), k = mt_mul(&l, &flat);
    float lx, ly;
    // Shut or from behind its outside is what the stylus finds, else the inside.
    if (!gx_pick(&k, x, y, lid.a < 45 ? .42f : 0, &lx, &ly)) return false;
    *along = -ly / MUSICBOX_D;
    return fabsf(lx) < MUSICBOX_W / 2 && *along > (lid.a < 45 ? 0 : .06f) && *along < 1.03f;
}

static void swing_lid(bool open)
{
    if (lid.open != open || lid.held) noise(S_CLACK, .5f, .8f, 0);
    lid.open = open;
    lid.held = false;
    keep.lid = open;
    if (!open) closer_to = 0;
    toy_changed();
}

static void self_end(void)              // the hand takes over from the START line
{
    if (self == AUTO_NO) return;
    self = AUTO_NO;
    b.home = view_front();
    b.homing = true;
    m.runs = m.spring > 1;
    m.speed = 0;
}

static float wrap(float d) { return d > TURN / 2 ? d - TURN : d < -TURN / 2 ? d + TURN : d; }

static void pen(int what, int x, int y)
{
    float a, r, u;
    if (!g) return;
    if (board && (what == PEN_ON || hand == H_BOARD)) { board_pen(what, x, y); return; }
    if (what == PEN_ON)
    {
        px0 = x; py0 = y;
        held_for = 0;
        still = true;
        self_end();
        tooth = tooth_at(x, y);
        float kx, ky;
        const mt q = toy_mt();
        const float c = m.crank;
        gx_where(&q, MUSICBOX_CX - sinf(c) * MUSICBOX_ARM, MUSICBOX_CRY - cosf(c) * MUSICBOX_ARM, MUSICBOX_CZ + .4f, &kx, &ky);
        const bool knob = b.r.m[8] > .15f && fabsf(x - kx) < 15 && fabsf(y - ky) < 14;
        if (!knob && tooth >= 0) { hand = H_COMB; pluck(tooth, .6f); return; }
        if (b.r.m[8] > .2f && turn_at(x, y, MUSICBOX_CX, MUSICBOX_CRY, MUSICBOX_CZ, &a, &r) && (knob || (r > .3f && r < MUSICBOX_ARM + .55f)))
        {
            hand = H_CRANK;
            angle = a;
            want = 0;
            if (m.runs) { m.runs = false; toy_top(); }
            motor = MOTOR_NO;
            m.crank_w = 0;
            noise(S_CLACK, .22f, .8f, .3f);
            return;
        }
        if (b.r.m[8] < -.2f && turn_at(x, y, MUSICBOX_KEYX, MUSICBOX_KEYY, -MUSICBOX_D / 2 - .6f, &a, &r) && r < 1.5f)
        {
            hand = H_KEY;
            angle = a;
            key_want = 0;
            m.runs = false;
            noise(S_CLACK, .3f, .8f, -.3f);
            return;
        }
        if (on_lid(x, y, &u)) { hand = H_LID; lid.hand = lid.a; return; }
        hand = H_BODY;
        body_down(&b, x, y);
        return;
    }
    if (abs(x - px0) + abs(y - py0) > 6) still = false;
    if (what == PEN_GO)
        switch (hand)
        {
        case H_COMB:
        {
            const int t = tooth_at(x, y);
            if (t < 0) { tooth = -1; break; }
            // A fast stylus passes several teeth between two looks.
            if (tooth < 0) { tooth = t; pluck(t, .5f); break; }
            for (int n = 0; tooth != t && n < MB_NOTES; n++) { tooth += t > tooth ? 1 : -1; pluck(tooth, .3f); }
            break;
        }
        case H_CRANK:
            if (!turn_at(x, y, MUSICBOX_CX, MUSICBOX_CRY, MUSICBOX_CZ, &a, &r)) break;
            // Close to the shaft the angle says little.
            if (r > .25f) { want = clampf(want + wrap(angle - a), -2.2f, 2.2f); angle = a; }
            break;
        case H_KEY:
            if (!turn_at(x, y, MUSICBOX_KEYX, MUSICBOX_KEYY, -MUSICBOX_D / 2 - .6f, &a, &r)) break;
            if (r > .12f) { key_want = clampf(key_want + wrap(a - angle), -2.5f, 2.5f); angle = a; }
            break;
        case H_LID:
            if (still) break;
            if (!lid.held && abs(x - px0) > abs(y - py0)) { hand = H_BODY; body_down(&b, x, y); break; }
            lid.held = true;
            lid.hand = clampf((lid.open ? LID_WIDE : 0) + (py0 - y) * 1.1f, 0, LID_WIDE);
            break;
        case H_BODY: body_move(&b, x, y); break;
        }
    if (what == PEN_OFF)
    {
        if (hand == H_BODY)
        {
            body_up(&b);
            if (still && held_for < 80 && (on_cylinder(x, y) || closer_to > 0)) { closer_to = closer_to > 0 ? 0 : 1; b.homing = true; b.home = view_front(); }
        }
        else if (hand == H_LID)
        {
            if (lid.held) swing_lid(lid.a > (lid.open ? 72 : 22));
            else if (still && held_for < 100) swing_lid(!lid.open);
        }
        else if (hand == H_KEY && m.spring > 1) { m.runs = true; m.speed = 0; toy_top(); }
        hand = H_NONE;
        want = key_want = 0;
        tooth = -1;
    }
}

static void tap_beat(void)              // A in rhythm: every tap is a beat of the crank
{
    const float beat = g->t.beat, s = beat / (since_tap * DT);
    tapped = since_tap < 600 ? clampf(s, 1, 14) : nominal();
    since_tap = 0;
    // It rests half a step before a beat. The tap brings that beat at once, then the hand goes on to the next.
    const float to = (floorf(m.at / beat) + 1) * beat;
    quick = to - m.at + .06f;
    slow = beat - .56f;
    motor = MOTOR_TAP;
}

static void keys(unsigned down, unsigned held, unsigned up)
{
    if (!g) return;
    if (board) { board_keys(down, held); return; }
    if (held & (KEY_LEFT | KEY_RIGHT | KEY_UP | KEY_DOWN)) { self_end(); closer_to = 0; resting = 0; }
    body_tilt(&b, held);
    if (down & KEY_A)
    {
        self_end();
        a_held = 0;
        if (m.runs) { m.runs = false; a_held = -1; toy_top(); }
        else tap_beat();
    }
    if (up & KEY_A) { if (motor == MOTOR_HOLD) motor = MOTOR_NO; a_held = -1; }
    if (down & KEY_X) { self_end(); board_open(true); return; }
    // Y: a tap for the lid, held for a close look.
    if (down & KEY_Y) y_held = 1;
    if (up & KEY_Y) { if (y_held > 0 && y_held < 24) swing_lid(!lid.open); y_held = 0; }
    if (held & KEY_Y && y_held && ++y_held == 24)
    {
        closer_to = closer_to > 0 ? 0 : 1;
        if (closer_to > 0 && !lid.open) swing_lid(true);
        b.homing = true;
        b.home = view_front();
    }
    if (held & KEY_A && a_held >= 0 && ++a_held == 22) motor = MOTOR_HOLD;
}

// ---------------------------------------------------------------------------
// 240 times a second

static void lid_move(void)
{
    if (lid.held)
    {
        const float to = clampf((lid.hand - lid.a) * 18, -700, 700);
        lid.w += (to - lid.w) * .25f;
        lid.a = clampf(lid.a + lid.w * DT, 0, LID_WIDE);
        return;
    }
    if (lid.open ? lid.a >= LID_WIDE : lid.a <= 0) return;
    // Up: the hand lifts it and lets it lean back. Down: it falls the last part.
    if (lid.open) lid.w += (clampf((LID_WIDE + 8 - lid.a) * 5, 40, 330) - lid.w) * .05f;
    else lid.w -= (240 + (LID_WIDE - lid.a) * 9) * DT;
    lid.a += lid.w * DT;
    if (lid.a >= LID_WIDE)
    {
        lid.a = LID_WIDE;
        noise(S_KNOCK, .3f, 1.05f, 0);
        body_nod(&b, 0, -.5f);
    }
    else if (lid.a <= 0)
    {
        const float hard = clampf(-lid.w / 420, 0, 1);
        lid.a = 0;
        noise(S_SHUT, .35f + hard * .6f, 1, 0);
        body_nod(&b, 0, 1.2f * hard);
        // The box closes over the teeth that still ring.
        for (int t = 0; t < MB_NOTES; t++) if (of_tooth[t] >= 0) snd_level(of_tooth[t], ring[t] * .3f);
    }
    if (lid.a <= 0 || lid.a >= LID_WIDE) lid.w = 0;
}

static void wind(float a)               // the key turned by a radians, positive winds
{
    static float part;
    if (a <= 0) return;                 // backwards the key only runs free on its ratchet
    if (m.spring >= MB_WOUND) return;
    m.spring += a * KEY_SECONDS;
    key_turn += a;
    part += a;
    if (part > .36f)
    {
        part -= .36f;
        noise(S_WIND, .5f + .4f * m.spring / MB_WOUND, .94f + .1f * m.spring / MB_WOUND, -.15f);
        body_nod(&b, 2, .12f);
    }
    if (m.spring >= MB_WOUND) { m.spring = MB_WOUND; noise(S_KNOCK, .5f, 1.2f, -.15f); }
}

static void self_step(void)
{
    self_for++;
    if (self == AUTO_TURN && (self_for > 200 || (!b.homing && self_for > 30))) { self = AUTO_WIND; self_for = 0; }
    else if (self == AUTO_WIND)
    {
        // The fingers turn it half round and take hold again.
        const float s = sinf(self_for * (TURN / 2 / 62)), before = m.spring;
        if (self_for % 124 < 62) wind(s * s * .17f);
        if (m.spring >= MB_WOUND || (self_for > 2000 && before == m.spring))
        {
            self = AUTO_BACK;
            self_for = 0;
            b.home = view_front();
            b.homing = true;
        }
    }
    else if (self == AUTO_BACK && (self_for > 200 || (!b.homing && self_for > 30))) { self = AUTO_NO; m.runs = true; m.speed = 0; toy_top(); }
}

static void step(void)
{
    if (!g) return;
    few = 6;
    body_step(&b);
    lid_move();
    held_for++;
    if (since_tap < 9999) since_tap++;
    if (self != AUTO_NO) self_step();
    if (hand == H_KEY)
    {
        const float d = clampf(key_want, -.09f, .09f);
        key_want -= d;
        wind(d);
    }
    // What the hand wants of the crank.
    const float ratio = mb_ratio(&g->t);
    float goal = 0;
    if (hand == H_CRANK) goal = want * 32;
    else if (play) goal = nominal() / ratio;
    else if (motor == MOTOR_HOLD) goal = tapped / ratio;
    else if (motor == MOTOR_TAP)
    {
        if (quick > 0) goal = clampf(quick * 24, 9, 24) / ratio;
        else if (slow > 0) goal = tapped / ratio;
        else motor = MOTOR_NO;
    }
    const float half0 = m.crank - TURN / 2;
    mb_hit_t hit[8];
    const bool ran = m.runs;
    const int n = mb_step(&m, &g->t, goal, hit, 8, DT);
    if (hand == H_CRANK) want -= m.crank_w * DT;
    if (motor == MOTOR_TAP) { if (quick > 0) quick -= m.speed * DT; else slow -= m.speed * DT; }
    if (ran)
    {
        key_turn = m.spring / KEY_SECONDS;
        if (!m.runs) { noise(S_GEAR, .7f, .8f, 0); toy_top(); }
    }
    else if (m.crank_w != 0 && half0 * (m.crank - TURN / 2) <= 0)       // twice a turn the worm meets its rough place
        noise(S_GEAR, clampf(.15f + fabsf(m.crank_w) * .03f, 0, .7f) * (shut() ? .5f : 1), .95f, .2f);
    for (int i = 0; i < n; i++)
    {
        const uint32_t pins = g->t.pin[hit[i].step];
        if (hit[i].what == MB_PLUCK) pluck_all(pins, hit[i].hard);
        else if (hit[i].what == MB_TOUCH) { for (int t = 0; t < MB_NOTES; t++) if (pins >> t & 1) damp(t); }
        else
        {
            // Backwards the pins only push the tips aside.
            const int k = __builtin_popcount(pins);
            noise(S_CLACK, clampf(.16f + hit[i].hard * .3f + k * .04f, 0, .6f) * (shut() ? .5f : 1), 1, 0);
            for (int t = 0; t < MB_NOTES; t++) if (pins >> t & 1) { damp(t); lift[t] = -.5f; }
        }
    }
    // Turned round and let go, it stands on its feet with the key towards the hand.
    if (hand == H_BODY) resting = 0;
    else if (resting >= 0 && !b.homing && self == AUTO_NO && b.r.m[8] < -.25f && fabsf(b.w[0]) + fabsf(b.w[1]) < 1 && ++resting > 40) { resting = -1; b.home = view_back(); b.homing = true; }
    static int rattle;
    if (rattle) rattle--;
    if (b.jolt > 4.5f && !rattle)
    {
        rattle = 14 + (int)(toy_random() * 16);
        noise(toy_random() < .5f ? S_KNOCK : S_CLACK, clampf(b.jolt * .06f, .1f, .7f), 1.05f, toy_random() - .5f);
        if (!lid.open && b.jolt > 7) lid.a = .01f + toy_random() * 2;
    }
}

// ---------------------------------------------------------------------------
// Once a picture

static void write_words(void)
{
    static const char *const ko[BUTTONS] = {"듣기", "곡", "비우기", "저장", "닫기"}, *const en[BUTTONS] = {"Play", "Tunes", "Clear", "Save", "Close"};
    memset(g->words, 0, sizeof(g->words));
    for (int i = 0; i < BUTTONS; i++)
    {
        const char *s = i == B_PLAY && play ? TX("멈춤", "Stop") : language_en ? en[i] : ko[i];
        const int w = utext_width_font(FONT_12, s);
        const uint16_t ink = i == B_PLAY && play ? T->on_accent : i == B_SAVE && !changed_ ? T->sub : T->text;
        words(g->words, WORDS_W, WORDS_H, i * 50 + (48 - w) / 2, 1, 48, s, FONT_12, ink, false);
    }
    words_send = true;
}

static void write_title(void)
{
    memset(g->title, 0, sizeof(g->title));
    const uint16_t ink = RGB15(7, 4, 4), faint = RGB15(13, 9, 7);
    // Large when it fits.
    int w = utext_width_font(FONT_16, g->name);
    const int font = w <= 98 ? FONT_16 : FONT_12;
    if (font == FONT_12) w = utext_width_font(FONT_12, g->name);
    words(g->title, TITLE_W, TITLE_H, w < 98 ? (98 - w) / 2 : 0, font == FONT_16 ? 0 : 2, 98, g->name, font, ink, false);
    w = utext_width_font(FONT_12, g->by);
    words(g->title, TITLE_W, TITLE_H, w < 98 ? (98 - w) / 2 : 0, 17, 98, g->by, FONT_12, faint, false);
    title_send = true;
}

static void frame(void)
{
    if (!g) return;
    if (names_en != language_en) { name_words(); words_new = true; }
    const int look = T->text ^ T->panel << 1 ^ T->sub << 2;
    if (look != words_key) { words_key = look; words_new = true; }
    if (title_new) { title_new = false; write_title(); }
    if (words_new && (board || slide > 0)) { words_new = false; write_words(); }
    if (asks != ASK_NO)
    {
        const int q = asks;
        asks = ASK_NO;
        if (q == ASK_TUNES) ask_tunes();
        else { items[0] = TX("비우기", "Clear"); ask(TX("핀을 모두 뽑을까요?", "Pull all pins out?"), items, 1, cleared); }
    }
    if (save_soon && toy_card() && player_ready()) { save_soon = false; if (save_tune()) toast(TX("저장했어요", "Saved")); }
    if (*absent && !board && hand == H_NONE && motor == MOTOR_NO && self == AUTO_NO && !m.runs && toy_card() && player_ready()) fetch_absent();

    closer += (closer_to - closer) * .14f;
    slide += ((board ? 1.f : 0.f) - slide) * .3f;
    if (fabsf((board ? 1.f : 0.f) - slide) < .01f) slide = board;
    if (play && hand == H_NONE)
    {
        const float x = m.at * CELL - scroll_to;
        if (x < 0 || x > WIDE - 3 * CELL) scroll_to = clampf(m.at * CELL - 2 * CELL, 0, scroll_most());
    }
    if (hand != H_BOARD || moved_way == 3) scroll += (scroll_to - scroll) * .25f;
    // The teeth: bent by the pin that comes, then swinging.
    const int at = (int)m.at, n = g->t.steps, next = (at + 1) % n;
    const float near_ = m.at - at - (1 - MB_LEAD);
    for (int t = 0; t < MB_NOTES; t++)
    {
        ring[t] *= .945f + t * -.0006f;
        if (ring[t] < .004f) ring[t] = 0;
        const float up = near_ > 0 && g->t.pin[next] >> t & 1 ? near_ / MB_LEAD : 0;
        lift[t] = up > 0 ? up : lift[t] * .5f;
    }
    pace += (m.speed - pace) * .1f;
    if (fabsf(pace) < .02f) pace = 0;
    static bool whirred;
    const float whirr = (m.runs ? .3f + .5f * m.drive : clampf(fabsf(m.speed) * .02f, 0, .16f)) * (shut() ? .55f : 1);
    const bool on = whirr >= .02f;
    snd_loop(0, S_WHIRR, whirr, m.runs ? .62f + .4f * m.drive : clampf(.5f + fabsf(m.speed) * .02f, .5f, 1));
    if (on && !whirred) forget_channels();              // it may have taken the channel of a tooth
    whirred = on;
}

static void vblank(void)
{
    if (!g) return;
    if (title_send && gx_live(MUSICBOX_TITLE_AT, g->title, sizeof(g->title))) title_send = false;
    else if (words_send && gx_live(MUSICBOX_WORDS_AT, g->words, sizeof(g->words))) words_send = false;
}

static void draw_pins(const mt *c)
{
    // The two faces of a pin that can be seen: its top and one side. Those at the back are left out.
    const int n = g->t.steps, r0 = (int)(MUSICBOX_R * 2048) - 20, r1 = (int)((MUSICBOX_R + .125f) * 2048), w = 80, d = 84, now_ = (int)(m.at * (32768.f / n)) + 2549;
    int left = PINS;
    gx_plain(c, BOTH, RGB15(31, 31, 30), RGB15(9, 9, 7));
    gx_strip(QUADS);
    for (int k = 0; k < n && left > 0; k++)
    {
        const int i = ((int)m.at + 2 - k + 2 * n) % n;  // from the comb over the top to the back
        uint32_t pins = g->t.pin[i];
        if (!pins) continue;
        const int a = (now_ - i * 32768 / n) & 32767;
        if (a > 15400 && a < 32300) continue;
        const int cs = g->cs[i][0], sn = g->cs[i][1];
        const int z0 = cs * r0 >> 12, y0 = sn * r0 >> 12, z1 = cs * r1 >> 12, y1 = sn * r1 >> 12, dz = -sn * d >> 13, dy = cs * d >> 13;
        for (; pins && left > 0; pins &= pins - 1, left--)
        {
            const int x = (int)((MUSICBOX_X0 + MUSICBOX_PITCH / 2) * 2048) + __builtin_ctz(pins) * (int)(MUSICBOX_PITCH * 2048);
            nrmi(0, sn * 511 >> 12, cs * 511 >> 12);
            vtxi(x - w, y1 - dy, z1 - dz); vtxi(x + w, y1 - dy, z1 - dz); vtxi(x + w, y1 + dy, z1 + dz); vtxi(x - w, y1 + dy, z1 + dz);
            const int s = a > 7000 && a < 16000 ? 1 : -1;
            nrmi(0, s * cs * 511 >> 12, -s * sn * 511 >> 12);
            vtxi(x - w, y0 + s * dy, z0 + s * dz); vtxi(x + w, y0 + s * dy, z0 + s * dz); vtxi(x + w, y1 + s * dy, z1 + s * dz); vtxi(x - w, y1 + s * dy, z1 + s * dz);
        }
    }
    gx_done();
}

static void draw_teeth(const mt *q)
{
    static uint8_t turn;
    turn ^= 1;
    const int y = (int)(MUSICBOX_CY * 2048), tip = (int)(MUSICBOX_TIP * 2048), gap = 150, wide = (int)(MUSICBOX_PITCH * 2048);
    gx_plain(q, SOLID, RGB15(23, 24, 25), 0);
    for (int t = 0; t < MB_NOTES; t++)
    {
        const int x0 = (int)(MUSICBOX_X0 * 2048) + t * wide + gap / 2, x1 = x0 + wide - gap;
        const int root = (int)((MUSICBOX_SLIT0 + (MUSICBOX_SLIT1 - MUSICBOX_SLIT0) * t / 17.f) * 2048), mid = (root + tip * 2) / 3;
        const float bend = lift[t] * .10f + (turn ? .085f : -.085f) * ring[t];
        const int up = (int)(bend * 2048), half = up * 2 / 5;
        const int glint = (int)(ring[t] * 9);
        gx_color(RGB15(23 + glint * 8 / 9, 24 + glint * 7 / 9, 25), RGB15(glint / 2, glint / 3, 0));
        gx_strip(QUAD_STRIP);
        nrmi(0, 480, 170);
        vtxi(x0, y, root); vtxi(x1, y, root);
        nrmi(0, 500, 90 + (int)(bend * 1400));
        vtxi(x0, y + half, mid); vtxi(x1, y + half, mid);
        nrmi(0, 490, -120 + (int)(bend * 1400));
        vtxi(x0, y + up, tip); vtxi(x1, y + up, tip);
        gx_done();
    }
}

static void draw_box(void)
{
    const mt q = toy_mt();
    const float dist = 30.5f - 14 * closer;
    float sx = 0, sy = 0;
    if (closer > .01f)
    {
        // The middle of the comb comes to the middle of the picture.
        const mt o = mt_move(-.3f, 1.0f, -.5f), c = mt_mul(&q, &o);
        sx = -c.m[0][3] / 4096.f * closer;
        sy = -c.m[1][3] / 4096.f * closer;
    }
    gx_begin(dist, sx, sy);
    const mt s = mt_move(b.at[0] + .5f, b.at[1] - 2.2f, -3.9f);
    gx_part(&s, &musicbox_part[MUSICBOX_SHADOW]);
    gx_part(&q, &musicbox_part[MUSICBOX_BOX]);
    const mt l = lid_mt(&q);
    gx_part(&l, &musicbox_part[MUSICBOX_LID]);
    if (lid.a > 2)
    {
        gx_part(&l, &musicbox_part[MUSICBOX_NAME]);
        mt o = mt_move(0, MUSICBOX_AY, MUSICBOX_AZ), t = mt_turn(0, -m.at * 360 / g->t.steps), c = mt_mul(&q, &o);
        c = mt_mul(&c, &t);
        gx_part(&c, &musicbox_part[MUSICBOX_CYLINDER]);
        draw_pins(&c);
        draw_teeth(&q);
        o = mt_move(MUSICBOX_FANX, MUSICBOX_FANY, MUSICBOX_FANZ);
        t = mt_turn(1, m.fan * 57.2958f);
        c = mt_mul(&q, &o);
        c = mt_mul(&c, &t);
        gx_part(&c, &musicbox_part[MUSICBOX_FAN]);
    }
    mt o = mt_move(MUSICBOX_CX, MUSICBOX_CRY, 0), t = mt_turn(2, -m.crank * 57.2958f), c = mt_mul(&q, &o);
    c = mt_mul(&c, &t);
    gx_part(&c, &musicbox_part[MUSICBOX_CRANK]);
    gx_part(&c, &musicbox_part[MUSICBOX_KNOB]);
    if (b.r.m[8] < .3f)
    {
        o = mt_move(MUSICBOX_KEYX, MUSICBOX_KEYY, -MUSICBOX_D / 2);
        t = mt_turn(2, key_turn * 57.2958f);
        c = mt_mul(&q, &o);
        c = mt_mul(&c, &t);
        gx_part(&c, &musicbox_part[MUSICBOX_KEY]);
    }
}

// ---- The board. Dots of the screen; higher z lies above.
#define FLAT (3u << 6 | 31u << 16 | 1u << 24 | 1u << 13)
static int ox;                                          // it slides in

static void box2(int x0, int y0, int x1, int y1, int z)
{
    const int a = (x0 + ox - 128) * 64, c = (x1 + ox - 128) * 64, t = (96 - y0) * 64, u = (96 - y1) * 64;
    if (a > 8400 || c < -8400) return;
    vtxi(a, u, z); vtxi(c, u, z); vtxi(c, t, z); vtxi(a, t, z);
}
static void tile(int x0, int y0, int x1, int y1, int z, uint16_t c)
{
    gx_color(c, 0);
    gx_strip(QUADS);
    box2(x0, y0, x1, y1, z);
    gx_done();
}
static void part_of(int x, int y, int w, int h, int z, int u, int v)    // of a picture
{
    const int a = (x + ox - 128) * 64, c = a + w * 64, t = (96 - y) * 64, d = t - h * 64;
    if (a > 8400 || c < -8400) return;
    texel(u, v + h); vtxi(a, d, z);
    texel(u + w, v + h); vtxi(c, d, z);
    texel(u + w, v); vtxi(c, t, z);
    texel(u, v); vtxi(a, t, z);
}

static void draw_board(void)
{
    static const uint8_t sharp[MB_NOTES] = {[8] = 1, [13] = 1, [16] = 1};
    const mt eye = mt_move(0, 0, -12.993f);
    const int n = g->t.steps, off = (int)(scroll + .5f), bar = g->t.beat * g->t.bar, end = n * CELL - off < WIDE ? BX + n * CELL - off : BX + WIDE;
    const uint16_t paper = T->panel, dim = blend(T->panel, T->sub, 40), beat = blend(T->panel, T->sub, 85), strong = blend(T->panel, T->sub, 150);   // from sub: in some themes line is nearly panel
    ox = (int)((1 - slide) * 256);
    gx_look(&eye, 8, 20, 0);
    gx_plain(&mt_one, FLAT, paper, 0);
    tile(2, STRIP + 1, 254, 191, 0, blend(T->line, T->sub, 60));
    tile(3, STRIP + 2, 253, 190, 20, paper);
    for (int i = 0; i < MB_NOTES; i++)
    {
        const int y = BY + (MB_NOTES - 1 - i) * ROW;
        if (i == (hand == H_BOARD ? line_ : cursor ? cur_row : -1)) tile(4, y, end, y + ROW, 60, blend(T->panel, T->accent, 70));
        else if (sharp[i]) tile(BX, y, end, y + ROW, 40, blend(T->panel, T->sub, 22));
    }
    // Where the notes lie, then steps, beats and bars.
    gx_color(dim, 0);
    gx_strip(QUADS);
    for (int i = 0; i <= MB_NOTES; i++) box2(BX, BY + i * ROW, end, BY + i * ROW + 1, 80);
    gx_done();
    const int first = off / CELL, last = (off + WIDE) / CELL;
    for (int k = 0; k < 3; k++)
    {
        gx_color(k == 2 ? strong : k == 1 ? beat : dim, 0);
        gx_strip(QUADS);
        for (int i = first; i <= last && i <= n; i++)
        {
            const int x = BX + i * CELL - off, kind = i % bar == 0 || i == n ? 2 : i % g->t.beat == 0 ? 1 : 0;
            if (kind != k || x < BX || x > BX + WIDE) continue;
            box2(x, k == 2 ? BY - 9 : BY, x + 1, BY + HIGH_ + 1, 90 + k * 10);
        }
        gx_done();
    }
    // The place under the comb.
    const int here = BX + (int)(m.at * CELL) - off;
    if (here >= BX && here < end) tile(here, BY - 9, here + 2, BY + HIGH_, 160, blend(T->panel, T->accent, 170));
    // Pins. Those the comb plucks right now light up.
    int left = 400;
    for (int k = 0; k < 2; k++)
    {
        gx_color(k ? T->accent : blend(T->text, T->panel, 30), 0);
        gx_strip(QUADS);
        for (int i = first; i <= last && i < n; i++)
        {
            const int x = BX + i * CELL - off;
            const bool sounds = (play || m.speed > .5f) && m.at >= i && m.at < i + 1.3f;
            if (sounds != k || x < BX - 6 || x > BX + WIDE - 5) continue;
            for (uint32_t p = g->t.pin[i]; p && left; p &= p - 1, left--)
            {
                const int y = BY + (MB_NOTES - 1 - __builtin_ctz(p)) * ROW;
                box2(x + 3 < BX ? BX : x + 3, y + 1, x + 9, y + 6, 200);
            }
        }
        gx_done();
    }
    // The cell under the stylus or the cursor.
    const int c = hand == H_BOARD ? col : cursor ? cur_col : -1, r = hand == H_BOARD ? line_ : cur_row;
    if (c >= 0 && r >= 0 && c >= first && c <= last)
    {
        const int x = BX + c * CELL - off, y = BY + (MB_NOTES - 1 - r) * ROW;
        gx_color(T->accent, 0);
        gx_strip(QUADS);
        box2(x, y - 1, x + CELL + 1, y + 1, 240); box2(x, y + ROW, x + CELL + 1, y + ROW + 2, 240);
        box2(x, y, x + 2, y + ROW + 1, 240); box2(x + CELL - 1, y, x + CELL + 1, y + ROW + 1, 240);
        gx_done();
    }
    // How much of the tune this is.
    const int all = n * CELL;
    tile(BX, BAR_Y + 1, BX + WIDE, BAR_Y + 3, 40, dim);
    tile(BX + off * WIDE / all, BAR_Y, BX + (all < off + WIDE ? all : off + WIDE) * WIDE / all, BAR_Y + 4, 60, T->sub);
    for (int i = 0; i < BUTTONS; i++)
    {
        const int x = 4 + i * 50;
        const bool on = i == button || (i == B_PLAY && play);
        tile(x, BTN_Y, x + 48, BTN_Y + BTN_H, 60, blend(T->line, T->text, 70));
        tile(x + 1, BTN_Y + 1, x + 47, BTN_Y + BTN_H - 1, 80, on ? T->accent : T->button);
    }
    // The names of the notes and the numbers of the bars.
    gx_image(&mt_one, FLAT, T->sub, 0, MUSICBOX_NAMES_TEX, MUSICBOX_NAMES_TPAL);
    gx_strip(QUADS);
    part_of(10, BY, 17, HIGH_, 100, 0, 0);
    for (int i = (off + CELL * bar - 1) / (CELL * bar); i * bar < n; i++)
    {
        const int x = BX + i * bar * CELL - off + 3, d = i + 1;
        if (x > BX + WIDE - 8) break;
        if (d > 99) break;
        if (d > 9) part_of(x, BY - 9, 4, 7, 180, 20, d / 10 * 7);
        part_of(x + (d > 9 ? 4 : 0), BY - 9, 4, 7, 180, 20, d % 10 * 7);
    }
    gx_done();
    gx_image(&mt_one, FLAT, RGB15(31, 31, 31), 0, MUSICBOX_WORDS_TEX, MUSICBOX_WORDS_TPAL);
    gx_strip(QUADS);
    part_of(4, BTN_Y + 1, 252, WORDS_H, 140, 0, 0);
    gx_done();
}

static void draw(void)
{
    if (!g) { gx_begin(27, 0, 0); return; }
    if (slide > 0) draw_board();
    else draw_box();
}

// ---------------------------------------------------------------------------
// The sheet: the comb with the pins that come, and what the hand does

static void sheet_comb(bool all)
{
    enum { X = 16, Y = 121, STEP_H = 4, ROWS_ = 8, TW = 5 };
    const int n = g->t.steps, at = (int)(m.at + .5f);
    uint32_t key = hi(at, (uint32_t)(uintptr_t)T->accent), on = 0;
    for (int t = 0; t < MB_NOTES; t++) if (ring[t] > .12f) on |= 1u << t;
    key = hi(hi(key, on), changed_ ? g->t.pin[at % n] ^ g->t.pin[(at + 1) % n] : 0);
    if (!area(0, X - 1, Y - 1, MB_NOTES * TW + 3, 62, key, all)) return;
    const uint16_t steel = blend(T->panel, T->text, 150);
    for (int k = 0; k < ROWS_; k++)
    {
        const uint32_t pins = g->t.pin[(at + k) % n];
        const int y = Y + 2 + (ROWS_ - 1 - k) * STEP_H;
        for (int t = 0; t < MB_NOTES; t++) if (pins >> t & 1) rect(TOP, X + t * TW, y, TW - 1, STEP_H - 1, k ? T->sub : T->accent);
    }
    // One piece of steel; the slits are shorter towards the high notes.
    rect(TOP, X, Y + 36, MB_NOTES * TW - 1, 23, steel);
    for (int t = 0; t < MB_NOTES; t++)
    {
        const int len = 18 - t * 2 / 3;
        if (on >> t & 1) rect(TOP, X + t * TW, Y + 36, TW - 1, len, T->accent);
        if (t) rect(TOP, X + t * TW - 1, Y + 36, 1, len, T->panel);
    }
}

static void top(bool all)
{
    char s[80] = "";
    if (!g) return;
    sheet_comb(all);
    row(1, 116, 119, 126, g->name, T->text, LEFT);
    if (board)
    {
        const int c = hand == H_BOARD && col >= 0 ? col : cursor ? cur_col : (int)(m.at + .5f) % g->t.steps, r = hand == H_BOARD ? line_ : cursor ? cur_row : -1;
        int pins = 0;
        for (int i = 0; i < g->t.steps; i++) pins += __builtin_popcount(g->t.pin[i]);
        const int bar = g->t.beat * g->t.bar;
        snprintf(s, sizeof(s), TX("%d마디 %d박", "bar %d, beat %d"), c / bar + 1, c % bar / g->t.beat + 1);
        row(2, 116, 135, 126, s, T->sub, LEFT);
        if (r >= 0 && r < MB_NOTES) snprintf(s, sizeof(s), TX("음 %s", "note %s"), mb_note[r]);
        else snprintf(s, sizeof(s), TX("핀 %d개", "%d pins"), pins);
        row(3, 116, 151, 126, s, r >= 0 ? T->accent : T->sub, LEFT);
        row(4, 116, 167, 126, changed_ ? TX("저장 전", "not saved yet") : keep.tune == OWN ? keep.file : TX("고치면 새 파일로 저장", "edits go to a copy"), T->sub, LEFT);
        return;
    }
    row(2, 116, 135, 126, g->by, T->sub, LEFT);
    const int beats = (int)(fabsf(pace) * 60 / g->t.beat + .5f);
    if (self != AUTO_NO) snprintf(s, sizeof(s), "%s", TX("태엽 감는 중", "winding the spring"));
    else if (pace < -.3f) snprintf(s, sizeof(s), "%s", TX("거꾸로 도는 중", "turning backwards"));
    else if (beats > 3) snprintf(s, sizeof(s), TX("1분에 %d박", "%d beats a minute"), beats);
    else snprintf(s, sizeof(s), TX("원래 빠르기 %d박", "its own tempo: %d"), g->t.tempo / g->t.beat);
    row(3, 116, 151, 126, s, beats > 3 || self != AUTO_NO ? T->accent : T->sub, LEFT);
    if (m.runs || self != AUTO_NO || hand == H_KEY)
        snprintf(s, sizeof(s), TX("태엽 %d:%02d", "spring %d:%02d"), (int)m.spring / 60, (int)m.spring % 60);
    else
    {
        // The notes in the air, from the lowest.
        size_t k = 0;
        s[0] = 0;
        for (int t = 0; t < MB_NOTES && k < 24; t++) if (ring[t] > .12f) k += snprintf(s + k, sizeof(s) - k, k ? " %s" : "%s", mb_note[t]);
        if (!k && lid.a < 6) snprintf(s, sizeof(s), "%s", TX("뚜껑 닫힘", "the lid is shut"));
    }
    row(4, 116, 167, 126, s, T->sub, LEFT);
}

// ---------------------------------------------------------------------------

static char line[3][40];
static int menu(const char *list[3])
{
    if (!g) return 0;
    snprintf(line[0], sizeof(line[0]), "%s", board ? TX("원통 말기", "Roll the cylinder up") : TX("원통 펼치기", "Unroll the cylinder"));
    snprintf(line[1], sizeof(line[1]), "%s", m.runs || self != AUTO_NO ? TX("태엽 멈추기", "Stop the spring") : TX("태엽 감아 두기", "Wind the spring"));
    snprintf(line[2], sizeof(line[2]), "%s", TX("곡", "Tunes"));
    for (int i = 0; i < 3; i++) list[i] = line[i];
    return 3;
}

static void chosen(int i)
{
    if (!g) return;
    if (i == 0) board_open(!board);
    else if (i == 2) ask_tunes();
    else if (m.runs || self != AUTO_NO) { self_end(); m.runs = false; toy_top(); }
    else
    {
        if (board) board_open(false);
        stop_all();
        closer_to = 0;
        self = AUTO_TURN;
        self_for = 0;
        b.home = view_back();
        b.homing = true;
        toy_top();
    }
}

static void taste(void)
{
    forget_channels();
    pluck(3, .4f); pluck(5, .3f); pluck(7, .5f);
}

static void lights_out(void)            // the page has stopped every sound; the console may be switched off like this
{
    if (!g) return;
    forget_channels();
    memset(ring, 0, sizeof(ring));
    motor = MOTOR_NO;
    a_held = -1;
    y_held = 0;
    save_tune();
}

static void card_back(void)             // the box lies in the drawer: its tune is written now, not when it is taken out
{
    if (g || !spare.there || !spare.changed || !toy_card()) return;
    if (!(g = big_alloc(sizeof(*g)))) return;           // later then, see enter()
    memset(g, 0, sizeof(*g));
    g->t = spare.t;
    keep.tune = spare.tune;
    memcpy(keep.file, spare.file, sizeof(keep.file));
    changed_ = true;
    if (save_tune())
    {
        spare.changed = false;
        spare.tune = keep.tune;
        memcpy(spare.file, keep.file, sizeof(spare.file));
    }
    changed_ = false;                   // refused: it still waits in spare, for enter()
    free(g);
    g = NULL;
}

static void forget(void);
static void forget_anyway(int i) { if (g && i == 0) { changed_ = false; forget(); } }
static void forget(void)                // the user's files stay
{
    if (g && !save_tune()) { if (!toy_card()) toy_no_card(); else ask_drop(forget_anyway); return; }
    free(g);
    g = NULL;
    keep.used = 0;
    enter();
}

const toy_t toy_musicbox = {
    .id = "musicbox", .make = MUSICBOX_MAKE, .ko = "오르골", .en = "Music box",
    .tip_ko = {"손잡이|돌리면 곡이 흘러요", "빗살|긁으면 차례로 울려요", "A·Y·X|돌리기 · 뚜껑 · 원통"},
    .tip_en = {"Crank|the tune follows the hand", "Comb|run along the teeth", "A Y X|turn, lid, pins"},
    .enter = enter, .leave = leave, .pen = pen, .keys = keys, .step = step, .frame = frame, .draw = draw, .vblank = vblank, .top = top,
    .menu = menu, .chosen = chosen, .taste = taste, .forget = forget, .dark = lights_out, .card = card_back, .save = &keep, .save_size = sizeof(keep)};
