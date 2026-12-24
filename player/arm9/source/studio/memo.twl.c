// Notes: the page above, the line being written and the keys below. Also
// edits TXT, MD and LRC files of the card, which keep their encoding.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <nds.h>
#include "shell.h"
#include "files.h"
#include "desk.h"
#include "cards.h"
#include "letters.h"
#include "icons.h"
#include "snap.h"
#include "photo_page.h"

enum { ROWS = 9 };
// The photo on the sheet, and on the card in a file beside the text.
enum { PIC_W = 80, PIC_H = 60, SHOT_W = 320, SHOT_H = 240, PRINT_W = PIC_W + PRINT_MORE_W, PRINT_H = PIC_H + PRINT_MORE_H, PRINT_X = 154 };
static editor_t *ed;
static char file[512];          // full path, "" = not written yet
static text_form_t form;
static bool touched;            // came from a draft: not on the card yet
static uint32_t draft_at, draft_revision;
static char asked[64];
static uint16_t *print;         // the photo of this note, or NULL
static bool with_photo;         // saves a note without a word

static const char *name_below(const char *path)
{
    const char *p = strrchr(path, '/');
    return p ? p + 1 : path;
}

const char *drawer_file(const char *path)
{
    size_t n = strlen(card());
    return !strncmp(path, card(), n) && !strncmp(path + n, DRAWER, sizeof(DRAWER) - 1) ? path + n + sizeof(DRAWER) - 1 : NULL;
}

// Squares need the whole width: beside a photo they are lines.
static int sheet(void) { return print && sp.sheet == SHEET_GRID ? SHEET_LINED : sp.sheet; }
static int width(void) { return print ? PRINT_X - 35 - 8 : 204; }
static void paper(void) { editor_wrap(ed, sheet() == SHEET_GRID ? 0 : width()); }

// "2026-12/1223-2114.txt" has its photo in "2026-12/1223-2114-p.jpg".
static bool photo_path(char *out, size_t size)
{
    const char *dot = strrchr(file, '.');
    return *file && drawer_file(file) && dot && dot > strrchr(file, '/') && snprintf(out, size, "%.*s-p.jpg", (int)(dot - file), file) < (int)size;
}

static void photo_read(void)
{
    static char path[512 + 8];
    free(print);
    print = NULL;
    if (!ON_DSI || !photo_path(path, sizeof(path)) || !file_there(path)) return;
    uint16_t *px = malloc(PIC_W * PIC_H * 2);
    if (px && photo_thumb(path, px, PIC_W, PIC_H)) print = snap_print(px, PIC_W, PIC_H);
    free(px);
    if (!print) toast(TX("사진은 있지만 보일 수 없어요", "Photo kept, but not shown"));
}

static bool page_open(const char *arg)
{
    ed = editor_new(TEXT_LIMIT + 8);
    if (!ed) return false;
    letters_begin();
    file[0] = 0;
    form = (text_form_t){TEXT_UTF8, false};
    touched = false;
    draft_at = ms();
    draft_revision = 0;
    if (arg && !strcmp(arg, "@draft"))
    {
        char name[NOTE_PATH];
        size_t n;
        const char *t = draft_get(name, &n);
        if (!t || !editor_set(ed, t, n)) { editor_free(ed); ed = NULL; return false; }
        touched = true;
        if (*name) full_path(name, file, sizeof(file));
        editor_seek(ed, 1 << 30);
    }
    else if (arg)
    {
        size_t n;
        errno = 0;
        char *t = text_read(arg, &n, &form);
        if (t && n == 1 && *t == '\n') n = 0;       // see save()
        if (!t || !editor_set(ed, t, n))
        {
            toast(errno == EFBIG ? TX("너무 긴 글이에요 (64 KB까지)", "Too long (up to 64 KB)") :
                                   TX("여기서 고칠 수 없는 글이에요", "This text cannot be edited here"));
            free(t);
            editor_free(ed);
            ed = NULL;
            return false;
        }
        free(t);
        snprintf(file, sizeof(file), "%s", arg);
    }
    keys_reset(sp.phone);
    photo_read();
    paper();
    return true;
}

static bool save(void)
{
    if (!touched && !editor_dirty(ed)) return true;
    size_t n;
    const char *t = editor_text(ed, &n);
    if (!*file && !n && !with_photo) return true;
    static note_t note;
    bool new = !*file;
    if (new)
    {
        char name[NOTE_PATH];
        note_begin(&note, NOTE_TEXT);
        if (!notes_name_new(note.date, "txt", name)) return save_failed_notice();
        strcpy(note.file, name);
        full_path(name, file, sizeof(file));
    }
    int was = form.encoding;
    // A file cannot be empty; a note may have nothing but its photo.
    if (!text_write(file, n ? t : "\n", n ? n : 1, &form))
    {
        if (new) file[0] = 0;
        return save_failed_notice();
    }
    if (new && !notes_put(&note)) save_failed_notice();
    if (was != form.encoding) toast(TX("새 글자가 있어 UTF-8로 저장", "Saved as UTF-8 for the new letters"));
    editor_saved(ed);
    touched = false;
    draft_clear();
    return true;
}

enum { SHOWS_CODE = 1, SHOWS_PHOTO };
static int showing;                 // on the upper screen instead of the text
enum { B_HIDE = 1 };

static void show(int what)
{
    showing = what;
    if (!what) desk_qr(NULL);
    redraw_all();
}

// ---------------------------------------------------------------------------
// The photo. It is on the card at once, and so is the note.

static void photo_taken(uint16_t *px)
{
    if (!px) return;
    static char path[512 + 8];
    uint8_t *yuv = big_alloc(SHOT_W * SHOT_H * 2);
    if (!yuv) toast(TX("메모리가 모자라요", "Not enough memory"));
    else
    {
        with_photo = touched = true;
        photo_to_yuv(yuv, px, SHOT_W * SHOT_H);
        if (save() && (!photo_path(path, sizeof(path)) || !snap_write(path, yuv, SHOT_W, SHOT_H))) save_failed_notice();
        with_photo = false;
        photo_read();
        paper();
    }
    free(yuv);
    free(px);
}

// Taken off, it is a photo of its own in the drawer, from where it can be binned.
static void photo_drop(void)
{
    static char path[512 + 8], to[NOTE_PATH + 16];
    static note_t n;
    if (!photo_path(path, sizeof(path))) return;
    note_begin(&n, NOTE_PHOTO);
    bool ok = notes_name_new(n.date, "jpg", n.file);
    if (ok) { full_path(n.file, to, sizeof(to)); ok = !rename(path, to) && notes_put(&n); }
    if (ok) toast(TX("사진은 서랍에 있어요", "The photo is in the drawer"));
    else save_failed_notice();
    photo_read();
    paper();
    redraw_all();
}

static void insert_song(void);

static void inserted(int i)
{
    if (i == 0) insert_song();
    if (i == 1)
    {
        const snap_want_t want = {TX("메모에 붙일 사진", "A photo for the note"), SHOT_W, SHOT_H, true};
        ask_photo(&want, photo_taken);
    }
    if (i == 2) show(SHOWS_PHOTO);
    if (i == 3) photo_drop();
}

static void page_close(void)
{
    if (showing) desk_qr(NULL);
    showing = 0;
    editor_free(ed);
    ed = NULL;
    free(print);
    print = NULL;
}

// What goes into the code: the selected words, or everything.
static const char *code_text(void)
{
    static char part[648];
    int a, b;
    size_t n;
    const char *t = editor_text(ed, &n);
    if (!editor_selection(ed, &a, &b)) return t;
    if (b - a >= (int)sizeof(part)) return "";
    memcpy(part, t + a, b - a);
    part[b - a] = 0;
    return part;
}

static void draw(bool all)
{
    size_t n;
    const char *t = editor_text(ed, &n);
    if (showing == SHOWS_PHOTO)
    {
        heading("", "");
        btn(B_HIDE, 78, 104, 100, 28, false, TX("닫기", "Close"));
        if (!all) return;
        static char path[512 + 8];
        uint16_t *px = malloc(192 * 144 * 2);
        panel(TOP, 8, 39, 240, 150);
        if (px && photo_path(path, sizeof(path)) && photo_thumb(path, px, 192, 144)) pixels_draw(TOP, px, 192, 192, 144, 32, 42);
        free(px);
        return;
    }
    if (showing)
    {
        heading("", "");
        if (desk_qr(code_text()))
        {
            if (all) fill(BOT, 0, STRIP, 256, 192 - STRIP, T->bg);
            if (all) label(BOT, 8, 74, 240, TX("휴대폰 카메라로 위 화면을 비추세요", "Point a phone's camera at the screen above"), T->text, CENTER);
            btn(B_HIDE, 78, 104, 100, 28, false, TX("닫기", "Close"));
            return;
        }
        toast(n ? TX("너무 길어요. L로 일부를 고르세요", "Too long. Select a part with L") : TX("아직 쓴 것이 없어요", "Nothing written yet"));
        show(0);
        return;
    }
    char left[96], first[72];
    const char *below = *file ? drawer_file(file) : "";
    if (below)
    {
        clip_line(first, sizeof(first), t);
        snprintf(left, sizeof(left), *first ? TX("메모 · %s", "Note · %s") : TX("새 메모", "New note"), first + (check_mark(first) ? 4 : 0));
    }
    else clip_text(left, sizeof(left), name_below(file));
    heading(left, touched || editor_dirty(ed) ? TX("쓰는 중", "Writing") : *file ? TX("저장됨", "Saved") : "");
    if (!below) title(TX("고치기", "Edit"));
    const bool grid = sheet() == SHEET_GRID;
    if (all)
    {
        panel(TOP, 8, 39, 240, 150);
        if (!grid) rect(TOP, 29, 40, 1, 148, blend(T->panel, RGB(236, 80, 110), 120));
        for (int i = 1; print && sheet() == SHEET_LINED && i <= ROWS; i++)
            rect(TOP, 35 + width(), 41 + i * 16, 206 - width(), 1, blend(T->panel, T->accent, 70));
        if (ON_DSI && print) print_draw(TOP, print, PRINT_W, PRINT_H, PRINT_X, 45);
    }
    editor_sheet(ed, TOP, grid ? 16 : 35, 42, grid ? 224 : width(), ROWS * 16, sheet(), all, true);
    int caret = editor_caret(ed), from = caret;
    while (from > 0 && t[from - 1] != '\n') from--;
    if (part(0, hi(hi(hi(editor_revision(ed), caret), editor_composing(ed)), 3)))
        keys_line(t + from, caret - from, editor_composing(ed), n ? NULL : TX("여기에 쓰면 위에 적혀요", "Type here, read above"));
    keys_draw(all, TX("줄바꿈", "Enter"));
}

static void looked(const char *text)
{
    if (!text || !*text) return;
    clip_text(asked, sizeof(asked), text);
    if (!editor_find(ed, text)) toast(TX("찾는 말이 없어요", "Not found"));
}

static void cutting(int c)
{
    int a, b;
    const bool some = editor_selection(ed, &a, &b);
    size_t n;
    switch (c)
    {
    case 0:
        editor_text(ed, &n);
        editor_seek(ed, 0);
        editor_mark(ed, true);
        editor_seek(ed, n);
        break;
    case 1: case 2:
        if (!some) toast(TX("L을 누르고 방향키로 고르세요", "Hold L and use the D-pad to select"));
        else editor_cut(ed, c == 2);
        break;
    case 3: if (!editor_paste(ed)) toast(TX("붙일 것이 없어요", "Nothing to paste")); break;
    case 4: show(SHOWS_CODE); break;
    }
}

static void insert_song(void)
{
    char line[256];
    int y, m, d, h, mi, s;
    clock_now(&y, &m, &d, &h, &mi, &s);
    int k = clock_minutes() ? snprintf(line, sizeof(line), "%d.%d.%d %d:%02d", y, m, d, h, mi) : 0;
    const now_playing_t *np = &now()->np;
    if (np->valid)
        snprintf(line + k, sizeof(line) - k, *np->info.tags.artist ? "%s♪ %s - %s" : "%s♪ %s", k ? " " : "",
                 *np->info.tags.title ? np->info.tags.title : name_below(np->path), np->info.tags.artist);
    editor_insert(ed, line);
}

static void menu(int c)
{
    static const char *items[5];
    switch (c)
    {
    case 0: editor_undo(ed); break;
    case 1: editor_redo(ed); break;
    case 2: editor_toggle_check(ed); break;
    case 3:
        // A file of the card stays as it is; only notes have a photo.
        if (!ON_DSI || (*file && !drawer_file(file))) { insert_song(); break; }
        items[0] = TX("날짜와 노래", "Date and song");
        items[1] = print ? TX("사진 다시 찍기", "Another photo") : TX("사진 붙이기", "Add a photo");
        items[2] = TX("사진 크게 보기", "Show the photo");
        items[3] = TX("사진 떼기", "Remove the photo");
        ask(TX("넣기", "Insert"), items, print ? 4 : 2, inserted);
        break;
    case 4:
        items[0] = TX("모두 고르기", "Select all");
        items[1] = TX("복사", "Copy");
        items[2] = TX("오려 두기", "Cut");
        items[3] = TX("붙이기", "Paste");
        items[4] = TX("QR로 보내기", "Send as QR");
        ask(TX("복사와 보내기", "Copy and send"), items, 5, cutting);
        break;
    case 5: ask_text(TX("글에서 찾기", "Find"), asked, 60, TX("찾을 말", "Words to find"), looked); break;
    case 6:
        sp.sheet = (sp.sheet + 1) % SHEET_COUNT;
        prefs_changed();
        paper();
        break;
    case 7:
        sp.phone = !sp.phone;
        prefs_changed();
        keys_reset(sp.phone);
        break;
    }
}

static void event(int id)
{
    if (showing) { show(0); return; }
    if (id == EV_ACTION) { back(); return; }
    if (id != EV_MENU) return;
    static const char *items[8];
    items[0] = TX("되돌리기", "Undo");
    items[1] = TX("다시 하기", "Redo");
    items[2] = TX("체크 표시 □ ■", "Check box");
    items[3] = !ON_DSI || (*file && !drawer_file(file)) ? TX("날짜와 노래", "Date and song") : TX("날짜, 노래, 사진", "Date, song, photo");
    items[4] = TX("복사와 보내기", "Copy, send");
    items[5] = TX("찾기", "Find");
    items[6] = sp.sheet == SHEET_LINED ? TX("종이: 줄", "Paper: lines") : sp.sheet == SHEET_GRID ?
               TX("종이: 원고지", "Paper: squares") : TX("종이: 백지", "Paper: plain");
    items[7] = sp.phone ? TX("글자판: 휴대폰", "Keys: phone") : TX("글자판: 두벌식", "Keys: full");
    ask(TX("메모장", "Notes"), items, 8, menu);
}

static bool input(const pad_t *p)
{
    if (showing)
    {
        if (p->down & (KEY_A | KEY_B)) { show(0); return true; }
        return false;
    }
    if (p->tap && p->y < STRIP) return false;
    if (p->down & (KEY_B | KEY_START)) return false;
    static bool line_touch;
    size_t n;
    const char *t = editor_text(ed, &n);
    if ((p->tap && p->y < 52) || (line_touch && p->touch))
    {
        line_touch = true;
        int caret = editor_caret(ed), from = caret;
        while (from > 0 && t[from - 1] != '\n') from--;
        if (p->tap) editor_seek(ed, from + keys_line_at(t + from, caret - from, p->x));
        return true;
    }
    line_touch = false;
    if (letters_input(ed, p)) return true;
    pad_t rest = *p;
    const uint32_t arrows = KEY_LEFT | KEY_RIGHT | KEY_UP | KEY_DOWN, pick = sp.left ? KEY_R : KEY_L;
    if (p->rep & arrows)
    {
        int a, b;
        const bool picking = p->held & pick;
        if (picking && !editor_selection(ed, &a, &b)) editor_mark(ed, true);
        if (!picking) editor_mark(ed, false);
        editor_key(ed, p->rep & KEY_LEFT ? KEYS_LEFT : p->rep & KEY_RIGHT ? KEYS_RIGHT : p->rep & KEY_UP ? KEYS_UP : KEYS_DOWN, NULL);
        return true;
    }
    if (p->down & KEY_A) { editor_key(ed, KEYS_ENTER, NULL); return true; }
    rest.up &= ~(uint32_t)(KEY_L | KEY_R);
    const char *text = NULL;
    int what = keys_input(&rest, &text);
    if (what != KEYS_NONE && !editor_key(ed, what, text) && what == KEYS_TEXT) toast(TX("더 쓸 자리가 없어요", "No room for more"));
    return true;
}

static void draft(void)
{
    const char *below = *file ? drawer_file(file) : "";
    if (!below) return;             // a file of the card is written by its owner only
    size_t n;
    const char *t = editor_text(ed, &n);
    draft_at = ms();
    draft_revision = editor_revision(ed);
    draft_put(STUDIO_MEMO, below, t, n);
}

static bool tick(void)
{
    // Unsaved words reach the card every 20 seconds, while the music has
    // enough in its buffer.
    if (ms() - draft_at >= 20000 && editor_revision(ed) != draft_revision && editor_dirty(ed) && player_ready()) draft();
    return false;
}

const page_t page_memo = {.ko = "메모장", .en = "Notes", .action_ko = "완료", .action_en = "Done", .open = page_open,
                          .leave = save, .close = page_close, .draw = draw, .event = event, .input = input, .tick = tick, .draft = draft};

// ---------------------------------------------------------------------------
// A new name for a file of the card. The extension stays.

static char old_name[512];

static void renamed(const char *text)
{
    if (!text || !*text) { back(); return; }
    static char path[512];
    const char *slash = strrchr(old_name, '/'), *dot = strrchr(old_name, '.');
    if (!slash || (dot && dot < slash)) dot = NULL;
    while (*text == ' ' || *text == '.') text++;
    if (!*text || strpbrk(text, "/\\:*?\"<>|") ||
        snprintf(path, sizeof(path), "%.*s%s%s", (int)(slash + 1 - old_name), old_name, text, dot ? dot : "") >= (int)sizeof(path))
        toast(TX("쓸 수 없는 이름이에요", "That name cannot be used"));
    else if (!strcmp(path, old_name)) {}
    else if (file_there(path) && strcasecmp(path, old_name)) toast(TX("같은 이름이 있어요", "That name is taken"));
    else if (rename(old_name, path)) save_failed_notice();
    else app_files_changed();
    back();
}

static bool rename_open(const char *arg)
{
    if (!arg) return false;
    snprintf(old_name, sizeof(old_name), "%s", arg);
    char name[256];
    snprintf(name, sizeof(name), "%s", name_below(arg));
    char *dot = strrchr(name, '.');
    if (dot && dot != name) *dot = 0;
    ask_text(TX("이름 바꾸기", "Rename"), name, 200, name, renamed);
    return true;
}
static void rename_draw(bool all)
{
    if (!all) return;
    heading(name_below(old_name), "");
    panel(TOP, 8, 40, 240, 146);
}

const page_t page_rename = {.ko = "이름 바꾸기", .en = "Rename", .open = rename_open, .draw = rename_draw};
