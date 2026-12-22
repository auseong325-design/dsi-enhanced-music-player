// Music collection pages. Uses the same theme, dirty regions and button
// renderer as the player. The lists keep one cursor for touch and keys.

static app_action_t act(action_t a, int32_t arg);
static bool library_touch, library_drag;
static int library_y, library_top;

static const char *catalog_state(void)
{
    const catalog_status_t *s = catalog_status();
    if (catalog_busy() && s->quiet) return TX("새 음악 확인 중","Checking for changes");
    if (library_filling() && !catalog_busy()) return TX("음악 찾는 중","Scanning");
    switch (s->phase)
    {
    case CAT_SCAN: return TX("음악 찾는 중","Scanning");
    case CAT_SORT: return TX("곡 정리 중","Sorting");
    case CAT_CANCELLED: return TX("찾기 중단","Scan stopped");
    case CAT_ERROR: return TX("찾기 실패","Scan failed");
    case CAT_VOLATILE: return TX("저장 실패","Save failed");
    case CAT_DONE: return TX("색인 완료","Indexed");
    default: return TX("찾기 전","Not scanned");
    }
}

// These pages show the index. Favorites, history and playlists do not.
static bool page_indexed(library_page_t p)
{
    return p==LIB_TITLES || p==LIB_GROUPS || p==LIB_ALBUM || p==LIB_RESULTS;
}

#include "ui_type.inc"

static void draw_library_top(const app_model_t *m)
{
    const library_view_t *v = m->library;
    const catalog_status_t *s = catalog_status();
    const bool filling = library_filling();
    uint32_t key = hi(hi(hi(hi(503, v->revision), s->phase), s->found), s->skipped);
    key = hi(hi(hi(key, s->unread), s->quiet), filling);
    if (v->page==LIB_KEYBOARD && v->naming) key=hi(key,m->np.count);
    if (!changed(TOP, 1, key)) return;
    if (v->page==LIB_KEYBOARD) { type_top(m); return; }
    region_set(TOP,2,false); // Draw a fresh keyboard panel when we come back.
    rect(TOP, 0, 16, 256, 176, T->bg);
    char detail[96];
    if (v->page==LIB_LISTS)
        snprintf(detail,sizeof(detail),TX("%d개",v->count==1 ? "%d item" : "%d items"),v->count);
    else
    {
        int count=filling ? (int)s->found : v->page==LIB_RESULTS ? v->matches : catalog_count();
        snprintf(detail,sizeof(detail),TX("%d곡",count==1 ? "%d track" : "%d tracks"),count);
    }
    text(TOP, FONT_16, 10, 24, 173, library_heading(), T->text);
    text_right(TOP, FONT_12, 182, 27, 64, detail, T->accent);
    rrect(TOP, 8, 49, 240, 89, T->panel);
    rect(TOP, 8, 51, 3, 85, T->accent);
    song_t song;
    if (v->page==LIB_LISTS)
    {
        int ignored;
        text(TOP, FONT_16, 18, 58, 218, v->count ? library_row(v->cursor,&ignored) : TX("저장한 목록이 없어요","No playlists yet"), T->text);
        text(TOP, FONT_12, 18, 85, 218, TX("대기열에서 X → M3U8 저장","Queue  X  →  Save M3U8"), T->sub);
        text(TOP, FONT_12, 18, 111, 218, TX("선택하면 순서대로 재생해요","Choose a list to play in order"), T->accent);
    }
    else if (library_song(v->cursor, &song))
    {
        int ignored;
        text(TOP, FONT_16, 18, 56, 218, library_row(v->cursor,&ignored), T->text);
        text(TOP, FONT_12, 18, 78, 220, song.artist && *song.artist ? song.artist : TX("가수 정보 없음","Unknown artist"), T->sub);
        text(TOP, FONT_12, 18, 96, 220, song.album && *song.album ? song.album : TX("앨범 정보 없음","Unknown album"), T->sub);
        snprintf(detail,sizeof(detail),"%d / %d   %s",v->cursor+1,v->count,
                 collection_contains(&song) ? TX("즐겨찾기","Favorites") : "");
        text(TOP, FONT_12, 18, 116, 220, detail, T->accent);
    }
    else
    {
        int count;
        const char *name = library_row(v->cursor,&count);
        const bool looking = filling && page_indexed(v->page);
        text(TOP, FONT_16, 18, 59, 222, looking ? TX("음악을 찾고 있어요","Looking for music") :
             *name ? name : TX("아직 비어 있어요","Empty"), T->text);
        if (filling) snprintf(detail,sizeof(detail),TX("다 찾으면 목록이 채워져요","The list fills in when done."));
        else snprintf(detail,sizeof(detail),TX("가수 %d   앨범 %d   장르 %d","Artists %d  Albums %d  Genres %d"),
                 catalog_groups(SORT_ARTIST),catalog_groups(SORT_ALBUM),catalog_groups(SORT_GENRE));
        text(TOP, FONT_12, 18, 86, 222, detail, T->sub);
        const char *source = catalog_root();
        text(TOP, FONT_12, 18, 111, 222, *source ? source : TX("카트리지 · 본체 SD","Cartridge and SD"), T->accent);
    }
    if (v->page==LIB_LISTS) snprintf(detail,sizeof(detail),"M3U · M3U8 · CUE");
    else if (s->phase == CAT_IDLE && !filling) snprintf(detail,sizeof(detail),TX("아래에서 전체 다시 찾기를 선택하세요","Select Rescan all to find music."));
    else snprintf(detail,sizeof(detail),TX("%s  %u곡 · 제외 %u",s->found==1 ? "%s  %u track  ·  skipped %u" : "%s  %u tracks  ·  skipped %u"),catalog_state(),s->found,s->skipped);
    if (v->page!=LIB_LISTS && s->unread)
    {
        size_t n=strlen(detail);
        snprintf(detail+n,sizeof(detail)-n,TX(" · 못 읽은 폴더 %u","  ·  unread %u"),s->unread);
    }
    text(TOP, FONT_12, 10, 147, 236, detail, T->sub);
    text(TOP, FONT_12, 10, 169, 236,
         v->searching ? TX("검색 중 · 잠시만 기다려 주세요","Searching. Please wait.") : TX("A 선택   B 뒤로   X 메뉴   Y 검색","A Select   B Back   X Menu   Y Find"), T->accent);
}

static void draw_library(const app_model_t *m)
{
    const library_view_t *v = m->library;
    if (v->page==LIB_KEYBOARD) { type_deck(m); return; }
    const catalog_status_t *s = catalog_status();
    const bool filling = library_filling(), indexed = page_indexed(v->page);
    uint32_t key = hi(hi(hi(hi(31,v->revision),s->phase),s->quiet),filling);
    if (!v->count && filling && indexed) key = hi(key,s->found);
    if (!changed(BOT, 1, key)) return;
    rect(BOT,0,22,256,170,T->bg);
    button(BOT,"pill46",2,25,46,14,false,TX("◀ 뒤로","◀ Back"));
    text(BOT,FONT_12,54,26,94,library_heading(),T->text);
    button(BOT,"pill48",152,25,48,14,false,TX("검색 Y","Find Y"));
    button(BOT,"pill48",205,25,48,14,false,TX("메뉴 X","Menu X"));
    if (!v->count)
    {
        char line[64];
        if (indexed && filling) snprintf(line,sizeof(line),TX("음악을 찾고 있어요 · %u곡","Looking for music: %u"),s->found);
        else snprintf(line,sizeof(line),"%s",v->searching ? TX("검색 중","Searching") :
                      indexed && !catalog_count() ? TX("아직 찾은 음악이 없어요","No music found yet") :
                      v->page==LIB_RESULTS ? TX("일치하는 곡이 없어요","No matches") : TX("목록이 비어 있어요","Nothing here yet"));
        text_center(BOT,FONT_12,6,95,244,line,T->text);
        text_center(BOT,FONT_12,6,118,244,indexed && !filling && !catalog_count() ?
                    TX("A를 누르면 음악을 찾아요","A Look for music") : TX("B로 돌아가기","B Back"),T->sub);
        return;
    }
    for (int i=0; i<8 && v->top+i<v->count; i++)
    {
        int pos=v->top+i, y=42+18*i, count;
        const char *name=library_row(pos,&count);
        bool sel=pos==v->cursor;
        if (sel) rrect(BOT,4,y,241,18,T->accent);
        else if (i) rect(BOT,8,y,233,1,T->line);
        text(BOT,FONT_12,11,y+3,count<0 ? 229 : 184,name,sel ? T->on_accent : T->text);
        if (count>=0)
        {
            char size[16];
            if (filling && v->page==LIB_HOME && pos<4) strcpy(size,"...");
            else snprintf(size,sizeof(size),"%d",count);
            text_right(BOT,FONT_12,192,y+3,46,size,sel ? T->on_accent : T->sub);
        }
    }
    if (v->count>8)
    {
        int h=144*8/v->count;
        if (h<10) h=10;
        rrect(BOT,249,42+(144-h)*v->top/(v->count-8),4,h,T->scroll);
    }
}

// The keyboard is modal. Back sits at the left of the header; the rest of
// the header is inert and nothing reaches the tabs below it.
enum { HIT_NONE = -1, HIT_BACK = -2, HIT_LINE = -3 };

static int keyboard_hit(int px, int py)
{
    if (py < CAP_HEADER) return px < CAP_BACK_WIDTH ? HIT_BACK : HIT_NONE;
    if (py < CAP_INPUT_BOTTOM) return px >= 4 && px < 252 ? HIT_LINE : HIT_NONE;
    for (int i = 0; i < CAP_COUNT; i++)
    {
        keycap_box_t b = keycap_box(i);
        if (px >= b.x && px < b.x + b.w && py >= b.y && py < b.y + b.h) return i;
    }
    return HIT_NONE;
}

static int keyboard_width(const char *s, int from, int to)
{
    char part[sizeof(((library_view_t *)0)->query)];
    memcpy(part, s + from, to - from);
    part[to - from] = 0;
    return utext_width_font(FONT_16, part);
}

// The boundary nearest to a tap, laid out as type_input draws the line:
// the text ends at the caret, the rest follows the caret 4 px later.
static int keyboard_caret_at(const library_view_t *v, int px)
{
    const int x = 31, w = 207;
    int n = (int)strlen(v->query), caret = v->caret < 0 ? 0 : v->caret > n ? n : v->caret;
    while (caret > 0 && ((uint8_t)v->query[caret] & 0xc0) == 0x80) --caret;
    int first = 0;
    if (keyboard_width(v->query, 0, caret) > w - 5)
    {
        while (first < caret && keyboard_width(v->query, first, caret) > w - 5)
        {
            first++;
            while (((uint8_t)v->query[first] & 0xc0) == 0x80) first++;
        }
    }
    int width = keyboard_width(v->query, first, caret);
    int best = caret, gap = abs(px - (x + width + 1));
    for (int i = first; i <= n;)
    {
        int edge = i < caret ? x + keyboard_width(v->query, first, i) :
                   i > caret ? x + width + 4 + keyboard_width(v->query, caret, i) : -1000;
        if (edge > -1000 && abs(px - edge) < gap) { gap = abs(px - edge); best = i; }
        if (i == n) break;
        i++;
        while (((uint8_t)v->query[i] & 0xc0) == 0x80) i++;
    }
    return best;
}

// A key is pressed when the stylus lifts. Sliding moves the focus to the
// key underneath; leaving the keys, or starting elsewhere, presses nothing.
static app_action_t touch_keyboard(const app_model_t *m, uint32_t down, uint32_t held,
                                   uint32_t up, int px, int py)
{
    int hit = keyboard_hit(px, py);
    if (down & KEY_TOUCH)
    {
        library_touch = true;
        library_drag = hit == HIT_NONE;
        library_y = hit;
        return hit >= 0 ? act(ACT_LIBRARY_FOCUS, hit) : act(ACT_NONE, 0);
    }
    if (!library_touch) return act(ACT_NONE, 0);
    if (up & KEY_TOUCH)
    {
        library_touch = false;
        if (library_drag || hit != library_y) return act(ACT_NONE, 0);
        if (hit == HIT_BACK) return act(ACT_LIBRARY_BACK, 0);
        if (hit == HIT_LINE) return act(ACT_LIBRARY_CARET, keyboard_caret_at(m->library, px));
        return act(ACT_LIBRARY_SELECT, hit);
    }
    if ((held & KEY_TOUCH) && !library_drag && hit != library_y)
    {
        if (hit < 0 || library_y < 0) { library_drag = true; return act(ACT_NONE, 0); }
        library_y = hit;
        return act(ACT_LIBRARY_FOCUS, hit);
    }
    return act(ACT_NONE, 0);
}

static app_action_t touch_library(const app_model_t *m, uint32_t down, uint32_t held,
                                  uint32_t up, int px, int py)
{
    const library_view_t *v=m->library;
    if (v->page==LIB_KEYBOARD) return touch_keyboard(m, down, held, up, px, py);
    if (down & KEY_TOUCH)
    {
        if (py<42 && px<52) return act(ACT_LIBRARY_BACK,0);
        if (py<42) return px>=203 ? act(ACT_MENU,1) : px>=150 ? act(ACT_SEARCH,0) : act(ACT_LIBRARY_HOME,0);
        library_touch=true;
        library_drag=false;
        library_y=py;
        library_top=v->top;
    }
    if (library_touch && (up & KEY_TOUCH))
    {
        library_touch=false;
        int pos=library_top+(library_y-42)/18;
        if (!library_drag && !v->count && library_y<186 && page_indexed(v->page) && !catalog_count())
            return act(ACT_LIBRARY_SELECT,-1);
        if (!library_drag && pos<v->count && library_y<186) return act(ACT_LIBRARY_SELECT,pos);
    }
    if (library_touch && (held & KEY_TOUCH))
    {
        int dy=py-library_y;
        if (dy>6 || dy< -6) library_drag=true;
        if (library_drag) return act(ACT_LIBRARY_TOP,library_top-dy/18);
    }
    return act(ACT_NONE,0);
}
