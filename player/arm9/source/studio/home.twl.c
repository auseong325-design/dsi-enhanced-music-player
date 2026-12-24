// The first page: something from the drawer above, nine tools below.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <nds.h>
#include "shell.h"
#include "icons.h"
#include "cards.h"
#include "../heard_now.h"
#include "../pc_sound.h"

enum { TILES = 9, FIND = 10, TOYS, DESK, TOOLS, BROWSE };

static int shown = -1;
static char caption[32];
static uint32_t turn;
static bool chosen;

static const struct { const char *ko, *en; uint8_t icon, page; } tile[TILES] = {
    {"메모장", "Notes", IC_MEMO, STUDIO_MEMO}, {"스티커 메모", "Sticky", IC_STICKY, STUDIO_STICKY},
    {"그림판", "Paint", IC_PAINT, STUDIO_PAINT}, {"그림일기", "Diary", IC_DIARY, STUDIO_DIARY},
    {"플립북", "Flipbook", IC_FLIP, STUDIO_FLIP}, {"믹스테이프", "Mixtape", IC_TAPE, STUDIO_TAPE},
    {"가사 맞추기", "Lyrics", IC_SYNC, STUDIO_SYNC}, {"녹음", "Voice", IC_VOICE, STUDIO_VOICE},
    {"스티커 사진", "Photo", IC_PHOTO, STUDIO_PHOTO}
};

// The same day of an earlier year first, then a month ago, then anything.
// The day decides which one, so the page is the same all day long.
static void choose(void)
{
    int y, m, d, h, mi, s, best = -1, score = 0, live = 0;
    clock_now(&y, &m, &d, &h, &mi, &s);
    uint32_t today = clock_minutes();
    for (int i = 0; i < notes_count(); i++)
    {
        const note_rec_t *r = notes_at(i);
        if (r->flags & NOTE_TRASHED) continue;
        live++;
        if (!r->date || !today) continue;
        int ny, nm, nd, nh, nmi, value = 0;
        notes_date(r->date, &ny, &nm, &nd, &nh, &nmi);
        if (ny < y && nm == m && nd == d) value = 1000 + (y - ny) * 10;
        else if (nd == d && (ny * 12 + nm) == y * 12 + m - 1) value = 500;
        if (value) value += (hi(hi(turn, d), i) >> 5) % 9;
        if (value > score) { score = value; best = i; }
    }
    shown = -1;
    if (!live) return;
    if (best < 0 || turn)
    {
        int pick = hi(hi(hi(turn, d), m), y) % live;
        for (int i = 0; i < notes_count(); i++)
            if (!(notes_at(i)->flags & NOTE_TRASHED) && !pick--) { best = i; break; }
        score = 0;
    }
    shown = best;
    const note_rec_t *r = notes_at(best);
    if (score >= 1000)
    {
        int ny, nm, nd, nh, nmi;
        notes_date(r->date, &ny, &nm, &nd, &nh, &nmi);
        snprintf(caption, sizeof(caption), y - ny == 1 ? TX("%d년 전 오늘", "%d year ago") : TX("%d년 전 오늘", "%d years ago"), y - ny);
    }
    else if (score >= 500) snprintf(caption, sizeof(caption), "%s", TX("한 달 전 오늘", "A month ago"));
    else if (r->date && today >= r->date && today - r->date < 1440) snprintf(caption, sizeof(caption), "%s", TX("오늘 넣은 것", "From today"));
    else snprintf(caption, sizeof(caption), "%s", TX("서랍 속 한 장", "From before"));
    if (!card_show(best)) shown = -1;
}

static bool page_open(const char *arg)
{
    chosen = false;
    shown = -1;
    card_clear();
    return true;
}

static void page_close(void) { card_free(); }

static void empty(bool all)
{
    // The cartridge of the drawer is the PC's now: nothing can be shown.
    const bool lent = pico_usb_shut();
    const unsigned waiting = lent ? pico_usb_waiting(NULL) : 0;
    if (!part(29, hi(hi(lent, waiting), notes_ready())) && !all) return;
    fill(TOP, 0, 38, 256, 154, T->bg);
    panel(TOP, 8, 40, 240, 146);
    if (!notes_ready() && !lent)
    {
        label(TOP, 8, 106, 240, TX("서랍을 여는 중", "Opening the drawer"), T->sub, CENTER);
        return;
    }
    // An open, empty drawer.
    const uint16_t wood = RGB(214, 170, 112), dark = RGB(140, 96, 56), in = RGB(120, 80, 48);
    rect(TOP, 88, 72, 80, 26, dark); rect(TOP, 90, 74, 76, 22, in);
    rect(TOP, 94, 78, 68, 18, RGB(98, 64, 38));
    rect(TOP, 82, 96, 92, 26, dark); rect(TOP, 84, 98, 88, 22, wood);
    rect(TOP, 84, 98, 88, 2, RGB(240, 206, 156));
    rrect(TOP, 118, 106, 20, 6, dark); rect(TOP, 120, 107, 16, 2, RGB(236, 224, 200));
    if (lent)
    {
        char line[64];
        snprintf(line, sizeof(line), TX("넣을 메모 %u장이 기다려요", "Notes that wait for it: %u"), waiting);
        for (unsigned i = 0; i < waiting && i < 3; i++) rect(TOP, 100 + i * 18, 76 - i % 2 * 2, 16, 20 + i % 2 * 2, note_colors[i]);
        label16(TOP, 8, 134, 240, TX("카트리지를 PC가 쓰고 있어요", "The PC has the cartridge"), T->text, CENTER);
        label(TOP, 8, 158, 240, waiting ? line : TX("연결을 끝내면 서랍이 열려요", "The drawer opens after the connection"), T->sub, CENTER);
        return;
    }
    label16(TOP, 8, 134, 240, TX("아직 비어 있어요", "Nothing here yet"), T->text, CENTER);
    label(TOP, 8, 158, 240, TX("노래를 들으며 첫 장을 남겨 보세요", "Leave the first page while a song plays"), T->sub, CENTER);
}

static void draw(bool all)
{
    if (pico_usb_shut()) { chosen = false; shown = -1; }
    else if (!chosen && notes_ready()) { chosen = true; choose(); }
    char date[40];
    date_text(clock_minutes(), false, date, sizeof(date));
    heading(TX("오늘의 서랍", "Today's drawer"), clock_minutes() ? date : "");
    if (shown >= 0) card_draw(caption, 'A', all);
    else empty(all);
    // The song the PC left, until it is taken.
    const resume_t *left = !ON_DSI || pico_usb_speaker() ? NULL : resume_offer();
    char resume[24] = "";
    if (left) snprintf(resume, sizeof(resume), TX("이어 듣기 %u:%02u", "Go on %u:%02u"), (unsigned)(left->at / 60000), (unsigned)(left->at / 1000 % 60));
    title(left && *left->title ? left->title : TX("서랍", "Drawer"));
    action(resume);
    for (int i = 0; i < TILES; i++)
    {
        btn_dim(pico_usb_closed(tile[i].page) != NULL);
        btn_icon(i, 6 + 83 * (i % 3), 27 + 47 * (i / 3), 78, 43, false, language_en ? tile[i].en : tile[i].ko, tile[i].icon);
    }
    if (!ON_DSI)
    {
        btn(BROWSE, 6, 171, 58, 18, false, TX("꺼내 보기", "Browse"));
        btn(FIND, 68, 171, 58, 18, false, TX("찾기", "Find"));
        btn(DESK, 130, 171, 58, 18, false, TX("탁상", "Desk"));
        btn(TOOLS, 192, 171, 58, 18, false, TX("도구", "Tools"));
        return;
    }
    btn_dim(pico_usb_closed(STUDIO_BROWSE) != NULL);
    btn(BROWSE, 6, 171, 46, 18, false, TX("보기", "Browse"));
    btn(FIND, 55, 171, 46, 18, false, TX("찾기", "Find"));
    btn_dim(pico_usb_closed(STUDIO_TOYS) != NULL);
    btn(TOYS, 104, 171, 47, 18, false, TX("장난감", "Toys"));
    btn_dim(false);
    btn(DESK, 154, 171, 46, 18, false, TX("탁상", "Desk"));
    btn(TOOLS, 203, 171, 46, 18, false, TX("도구", "Tools"));
}

static void tools(void);
static void tool(int choice)
{
    switch (choice)
    {
    case 0: sp.left = !sp.left; break;
    case 1: sp.phone = !sp.phone; break;
    case 2: sp.note_show = (sp.note_show + 1) % 3; break;
    case 3: turn++; chosen = false; return;
    case 4:
        browse_kind(-2);
        go(STUDIO_BROWSE, NULL);
        return;
    case 5: go(STUDIO_MONTH, NULL); return;
    case 6: go(STUDIO_SCAN, NULL); return;
    default: return;
    }
    prefs_changed();
    tools();
}

static void tools(void)
{
    static const char *items[7];
    items[0] = sp.left ? TX("왼손으로 쓰기", "Left hand") : TX("오른손으로 쓰기", "Right hand");
    items[1] = sp.phone ? TX("글자판: 휴대폰", "Keys: phone pad") : TX("글자판: 두벌식", "Keys: full");
    items[2] = sp.note_show == 0 ? TX("곡 메모: 펼치기", "Song notes: open") : sp.note_show == 1 ?
               TX("곡 메모: 모서리", "Song notes: corner") : TX("곡 메모: 숨기기", "Song notes: hide");
    items[3] = TX("다른 것 꺼내기", "Show another");
    items[4] = TX("휴지통 열기", "Open the bin");
    items[5] = TX("이달의 노래", "Songs of the month");
    items[6] = TX("QR 읽기", "Read a QR code");
    ask(TX("서랍 도구", "Drawer tools"), items, pico_usb_shut() ? 3 : ON_DSI ? 7 : 5, tool);     // the others need the card
}

static void found(const char *text)
{
    if (!text || !*text) return;
    browse_find(text);
    go(STUDIO_BROWSE, NULL);
}

static void event(int id)
{
    const char *closed = pico_usb_closed(STUDIO_BROWSE);
    if (id >= 0 && id < TILES) go(tile[id].page, NULL);
    else if (closed && (id == BROWSE || id == FIND)) toast(closed);
    else if (id == BROWSE) { browse_kind(-1); go(STUDIO_BROWSE, NULL); }
    else if (id == FIND) ask_text(TX("서랍에서 찾기", "Find in the drawer"), "", 60, TX("메모, 곡 제목, 가수", "Words, title or artist"), found);
    else if (id == TOYS) go(STUDIO_TOYS, NULL);
    else if (id == DESK) go(STUDIO_DESK, NULL);
    else if (id == EV_ACTION && ON_DSI) resume_take();
    else if (id == TOOLS || id == EV_MENU) tools();
}

static bool input(const pad_t *p)
{
    // A plays the song of the card, or opens its book, until a tile is chosen with the keys.
    if ((p->down & KEY_A) && focus() < 0 && shown >= 0 && *card_note()->title) { note_follow(card_note()); return true; }
    if ((p->down & KEY_X) && shown >= 0) { open_note(shown); return true; }
    if ((p->down & KEY_Y) && notes_ready()) { turn++; chosen = false; redraw_all(); return true; }
    return false;
}

static bool tick(void)
{
    static bool was;
    bool r = notes_ready(), changed = r != was;
    was = r;
    return card_tick() || changed;
}

const page_t page_home = {.ko = "서랍", .en = "Drawer", .open = page_open, .close = page_close, .draw = draw, .event = event,
                          .input = input, .tick = tick};
